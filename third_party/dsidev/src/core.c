/* SPDX-License-Identifier: MIT */
#include "ddev.h"
#include "ddev_storage.h"
#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Restrict components to portable FAT names and reject symlinks on native hosts too. */
int ddev_path(Ddev *d, const char *relative, char out[DDEV_PATH]) {
    size_t n = strlen(relative), root = strlen(d->root);
    if (!n || n > 160 || root + n + 2 > DDEV_PATH || relative[0] == '/' || relative[n - 1] == '/')
        return EINVAL;
    const char *component = relative;
    for (const char *p = relative;; p++) {
        unsigned char c = *p;
        if (!c || c == '/') {
            size_t len = p - component;
            if (!len || component[0] == '.' || component[len - 1] == '.' ||
                component[len - 1] == ' ')
                return EINVAL;
            component = p + 1;
        } else if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                     c == '_' || c == '-' || c == '.'))
            return EINVAL;
        if (!c)
            break;
    }
    memcpy(out, d->root, root);
    out[root] = '/';
    memcpy(out + root + 1, relative, n + 1);
    /* FAT is case insensitive; reserve staging suffixes irrespective of case. */
    for (const char *p = relative; *p; p++) {
        if (strlen(p) >= 5 && *p == '.' && (p[1] == 'd' || p[1] == 'D') &&
            (p[2] == 'd' || p[2] == 'D') && (p[3] == 'e' || p[3] == 'E') &&
            (p[4] == 'v' || p[4] == 'V') && (!p[5] || p[5] == '/'))
            return EINVAL;
    }
#ifndef __NDS__
    for (char *p = out + root + 1;; p++) {
        if (*p == '/' || !*p) {
            char c = *p;
            *p = 0;
            struct stat st;
            int result = lstat(out, &st);
            *p = c;
            if (result == 0 && S_ISLNK(st.st_mode))
                return EACCES;
            if (!c)
                break;
        }
    }
#endif
    return 0;
}
static int path_argument(Ddev *d, const uint8_t **p, size_t *n, char out[DDEV_PATH]) {
    const uint8_t *end = memchr(*p, 0, *n);
    if (!end)
        return EINVAL;
    size_t used = (size_t)(end - *p) + 1;
    int rc = ddev_path(d, (const char *)*p, out);
    *p += used;
    *n -= used;
    return rc;
}
static int mkdirs(char *path) {
    /* A mounted FAT volume is not a directory to create ("sd:" is invalid to mkdir). */
    char *start = path + 1;
    char *drive = strchr(path, ':');
    if (drive) {
        if (drive[1] != '/' || !drive[2])
            return EINVAL;
        start = drive + 2;
    }
    for (char *p = start;; p++) {
        if (*p == '/' || !*p) {
            char c = *p;
            *p = 0;
            int rc = mkdir(path, 0700);
            int err = errno;
            struct stat st;
            int good = rc == 0 || (err == EEXIST && stat(path, &st) == 0 && S_ISDIR(st.st_mode));
            *p = c;
            if (!good)
                return err ? err : ENOTDIR;
            if (!c)
                break;
        }
    }
    return 0;
}
int ddev_init(Ddev *d, const char *root, const DdevHooks *hooks) {
    memset(d, 0, sizeof *d);
    if (!root[0])
        return EINVAL;
    if (strlen(root) > 64)
        return ENAMETOOLONG;
    strcpy(d->root, root);
    if (hooks)
        d->hooks = *hooks;
    char copy[DDEV_PATH];
    strcpy(copy, root);
    return mkdirs(copy);
}
void ddev_close(Ddev *d) {
    if (d->writer)
        fclose(d->writer);
    d->writer = NULL;
    d->testing = 0;
    d->held = 0;
    d->frames = 0;
}
static int durable_close(FILE *file) {
    int rc = fflush(file) == 0 ? 0 : (errno ? errno : EIO);
    if (!rc && fsync(fileno(file)) < 0 && errno != ENOSYS && errno != EINVAL)
        rc = errno;
    if (fclose(file) != 0 && !rc)
        rc = errno ? errno : EIO;
    return rc;
}
int ddev_execute(Ddev *d, const uint8_t *p, size_t n, uint8_t *out, size_t *out_n) {
    *out_n = 0;
    if (!n)
        return EINVAL;
    unsigned op = *p++;
    n--;
    char path[DDEV_PATH];
    int rc;
    switch (op) {
    case DDEV_PING:
        if (n)
            return EINVAL;
        memcpy(out, "ready", 5);
        *out_n = 5;
        return 0;
    case DDEV_BEGIN: {
        if ((rc = path_argument(d, &p, &n, path)))
            return rc;
        if (n != 36 || ddev_u32(p) > 16 * 1024 * 1024)
            return EINVAL;
        if (d->writer) {
            fclose(d->writer);
            d->writer = NULL;
        }
        strcpy(d->target, path);
        if (strlen(path) + 6 >= sizeof d->temporary)
            return ENAMETOOLONG;
        strcpy(d->temporary, path);
        strcat(d->temporary, ".ddev");
#ifndef __NDS__
        struct stat st;
        if (lstat(d->temporary, &st) == 0 && S_ISLNK(st.st_mode))
            return EACCES;
#endif
        if ((rc = ddev_restore(d->target)))
            return rc;
        d->writer = fopen(d->temporary, "wb");
        if (!d->writer)
            return errno;
        d->expected = ddev_u32(p);
        d->offset = 0;
        memcpy(d->digest, p + 4, 32);
        ddev_sha_init(&d->sha);
        return 0;
    }
    case DDEV_CHUNK_WRITE:
        if (!d->writer || n < 4 || n - 4 > DDEV_CHUNK || ddev_u32(p) != d->offset ||
            n - 4 > d->expected - d->offset)
            return EINVAL;
        if (fwrite(p + 4, 1, n - 4, d->writer) != n - 4)
            return EIO;
        ddev_sha_update(&d->sha, p + 4, n - 4);
        d->offset += (uint32_t)n - 4;
        return 0;
    case DDEV_FINISH: {
        if (n || !d->writer || d->offset != d->expected)
            return EINVAL;
        uint8_t digest[32];
        ddev_sha_final(&d->sha, digest);
        rc = durable_close(d->writer);
        d->writer = NULL;
        if (!ddev_equal(digest, d->digest, 32)) {
            remove(d->temporary);
            return EBADMSG;
        }
        if (rc)
            return rc;
        return ddev_replace(d->temporary, d->target);
    }
    case DDEV_READ: {
        if ((rc = path_argument(d, &p, &n, path)))
            return rc;
        if (n != 4)
            return EINVAL;
        if ((rc = ddev_restore(path)))
            return rc;
        FILE *f = fopen(path, "rb");
        if (!f)
            return errno;
        rc = fseek(f, (long)ddev_u32(p), SEEK_SET);
        if (!rc) {
            *out_n = fread(out, 1, DDEV_CHUNK, f);
            if (ferror(f))
                rc = EIO;
        }
        fclose(f);
        return rc ? EIO : 0;
    }
    case DDEV_LIST: {
        if (n == 1 && p[0] == 0) {
            strcpy(path, d->root);
            p++;
            n--;
        } else if ((rc = path_argument(d, &p, &n, path)))
            return rc;
        if (n)
            return EINVAL;
        DIR *dir = opendir(path);
        if (!dir)
            return errno;
        struct dirent *entry;
        while ((entry = readdir(dir))) {
            if (entry->d_name[0] == '.')
                continue;
            size_t len = strlen(entry->d_name);
            if (*out_n + len + 1 > DDEV_CHUNK) {
                closedir(dir);
                return EOVERFLOW;
            }
            memcpy(out + *out_n, entry->d_name, len);
            *out_n += len;
            out[(*out_n)++] = '\n';
        }
        closedir(dir);
        return 0;
    }
    case DDEV_DELETE:
    case DDEV_MKDIR:
    case DDEV_LAUNCH:
        if ((rc = path_argument(d, &p, &n, path)))
            return rc;
        if (n)
            return EINVAL;
        if (op == DDEV_MKDIR)
            return mkdirs(path);
        if (op == DDEV_DELETE)
            return remove(path) == 0 ? 0 : errno;
        if (d->writer || (d->hooks.idle && !d->hooks.idle()))
            return EBUSY;
        if (!d->hooks.launch)
            return ENOTSUP;
        /* Defer launch until its acknowledgement has reached the host. */
        {
            struct stat st;
            if (stat(path, &st) || !S_ISREG(st.st_mode))
                return ENOENT;
        }
        if (strlen(path) < 4 || strcmp(path + strlen(path) - 4, ".nds"))
            return EINVAL;
        strcpy(d->launch_path, path);
        return 0;
    case DDEV_TEST:
        if (d->hooks.idle && !d->hooks.idle())
            return EBUSY;
        if (!n || p[n - 1] || memchr(p, 0, n - 1) || n > 80 || !d->hooks.test)
            return EINVAL;
        d->testing = 1;
        d->held = 0;
        d->frames = 0;
        rc = d->hooks.test((const char *)p, (char *)out, DDEV_CHUNK);
        if (rc) {
            d->testing = 0;
            return rc;
        }
        *out_n = strnlen((char *)out, DDEV_CHUNK);
        return 0;
    case DDEV_INPUT:
        if (!d->testing)
            return EACCES;
        if (n != 16 || ddev_u32(p + 4) > 600 || ddev_u32(p + 8) > 255 || ddev_u32(p + 12) > 191 ||
            (ddev_u32(p) & ~0x1fffU))
            return EINVAL;
        d->held = ddev_u32(p);
        d->frames = ddev_u32(p + 4);
        d->x = ddev_u32(p + 8);
        d->y = ddev_u32(p + 12);
        return 0;
    case DDEV_CAPTURE:
        if (!d->testing || !d->hooks.capture)
            return EACCES;
        if (n)
            return EINVAL;
        if ((rc = ddev_path(d, "results", path)))
            return rc;
        if ((rc = mkdirs(path)))
            return rc;
        return d->hooks.capture(path);
    case DDEV_RETURN:
        if (n)
            return EINVAL;
        d->testing = 0;
        d->held = 0;
        d->frames = 0;
        return 0;
    default:
        return ENOTSUP;
    }
}
void ddev_input_frame(Ddev *d, unsigned *held, unsigned *pressed, unsigned *x, unsigned *y) {
    if (!d->testing || !d->frames) {
        d->previous = 0;
        return;
    }
    *held |= d->held;
    *pressed |= d->held & ~d->previous;
    *x = d->x;
    *y = d->y;
    d->previous = d->held;
    d->frames--;
}
