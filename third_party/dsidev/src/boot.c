/* SPDX-License-Identifier: MIT */
#include "ddev_boot.h"
#include "ddev_crypto.h"
#include "ddev_storage.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
static int save(const char *name, const char *path) {
    size_t length = strlen(path);
    if (strncmp(path, "sd:/DSiDev/work/", 15) || length > 239)
        return EINVAL;
    unsigned char data[272] = {0};
    memcpy(data, path, length);
    DdevSha s;
    ddev_sha_init(&s);
    ddev_sha_update(&s, data, 240);
    ddev_sha_final(&s, data + 240);
    char temporary[80];
    snprintf(temporary, sizeof temporary, "%s.tmp", name);
    FILE *f = fopen(temporary, "wb");
    if (!f)
        return errno;
    int rc = fwrite(data, sizeof data, 1, f) == 1 ? 0 : EIO;
    if (fflush(f) && !rc)
        rc = EIO;
    if (!rc && fsync(fileno(f)) < 0 && errno != ENOSYS && errno != EINVAL)
        rc = errno;
    if (fclose(f) && !rc)
        rc = EIO;
    if (!rc)
        rc = ddev_replace(temporary, name);
    return rc;
}
static int load(const char *name, char *path, size_t capacity) {
    unsigned char data[272], digest[32];
    int recovery = ddev_restore(name);
    if (recovery)
        return recovery;
    FILE *f = fopen(name, "rb");
    if (!f)
        return errno;
    int good = fread(data, sizeof data, 1, f) == 1;
    fclose(f);
    if (!good)
        return EIO;
    DdevSha s;
    ddev_sha_init(&s);
    ddev_sha_update(&s, data, 240);
    ddev_sha_final(&s, digest);
    if (!ddev_equal(digest, data + 240, 32) || !memchr(data, 0, 240) ||
        strncmp((char *)data, "sd:/DSiDev/work/", 15) || strlen((char *)data) >= capacity)
        return EINVAL;
    strcpy(path, (char *)data);
    return 0;
}
int ddev_boot_pending(const char *path) {
    char recovering[240];
    if (!load("sd:/DSiDev/recovering", recovering, sizeof recovering) &&
        !strcmp(path, recovering)) {
        remove("sd:/DSiDev/recovering");
        return 0;
    }
    return save("sd:/DSiDev/pending", path);
}
int ddev_boot_ready(const char *path) {
    int rc = save("sd:/DSiDev/good", path);
    if (!rc)
        remove("sd:/DSiDev/pending");
    return rc;
}
int ddev_boot_recover(char *path, size_t capacity) {
    char pending[240];
    if (load("sd:/DSiDev/pending", pending, sizeof pending))
        return ENOENT;
    if (load("sd:/DSiDev/good", path, capacity))
        return ENOENT;
    /* One fallback attempt per failed launch. A broken known-good image must not loop. */
    if (save("sd:/DSiDev/recovering", path))
        return EIO;
    if (remove("sd:/DSiDev/pending"))
        return errno;
    return 0;
}

/* DSWiFi's PRNG has only 32 bits of state. A durable, authenticated counter
 * prevents session reuse across resets without depending on that entropy. */
static int counter_value(const char *name, const uint8_t key[32], uint64_t *count) {
    uint8_t data[40], mac[32];
    int recovery = ddev_restore(name);
    if (recovery)
        return recovery;
    FILE *f = fopen(name, "rb");
    if (!f)
        return errno;
    int good = fread(data, sizeof data, 1, f) == 1;
    fclose(f);
    if (!good)
        return EIO;
    ddev_hmac(key, "counter", data, 8, NULL, 0, mac);
    if (!ddev_equal(mac, data + 8, 32))
        return EBADMSG;
    *count = (uint64_t)ddev_u32(data) << 32 | ddev_u32(data + 4);
    return 0;
}
int ddev_boot_nonce(const uint8_t key[32], uint8_t nonce[16]) {
    const char *name = "sd:/DSiDev/session", *temporary = "sd:/DSiDev/session.tmp";
    uint64_t count = 0, other = 0;
    int first = counter_value(name, key, &count), second = counter_value(temporary, key, &other);
    /* Never silently reset a damaged counter and reuse an authenticated session. */
    if (first && second && (first != ENOENT || second != ENOENT))
        return EBADMSG;
    if (other > count)
        count = other;
    if (count == UINT64_MAX)
        return EOVERFLOW;
    count++;
    uint8_t data[40], mac[32];
    ddev_put32(data, (uint32_t)(count >> 32));
    ddev_put32(data + 4, (uint32_t)count);
    ddev_hmac(key, "counter", data, 8, NULL, 0, data + 8);
    FILE *f = fopen(temporary, "wb");
    if (!f)
        return errno;
    int rc = fwrite(data, sizeof data, 1, f) == 1 ? 0 : EIO;
    if (fflush(f) && !rc)
        rc = EIO;
    if (!rc && fsync(fileno(f)) < 0 && errno != ENOSYS && errno != EINVAL)
        rc = errno;
    if (fclose(f) && !rc)
        rc = EIO;
    if (!rc)
        rc = ddev_replace(temporary, name);
    if (rc)
        return rc;
    ddev_hmac(key, "session", data, 8, NULL, 0, mac);
    memcpy(nonce, mac, 16);
    return 0;
}
