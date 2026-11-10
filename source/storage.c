#include "storage.h"
#include <errno.h>
#include <stdio.h>
#include <sys/stat.h>

static int backup_name(const char *path, char *backup, size_t size) {
    if (snprintf(backup, size, "%s.bak", path) >= (int)size) {
        errno = ENAMETOOLONG;
        return -1;
    }
    return 0;
}
int storage_recover(const char *path) {
    struct stat st;
    if (stat(path, &st) == 0)
        return 0;
    if (errno != ENOENT)
        return -1;
    char backup[256];
    if (backup_name(path, backup, sizeof backup))
        return -1;
    if (stat(backup, &st) == 0)
        return rename(backup, path);
    return errno == ENOENT ? 0 : -1;
}
int storage_replace(const char *temporary, const char *path) {
    char backup[256];
    struct stat st;
    if (backup_name(path, backup, sizeof backup) || storage_recover(path))
        return -1;
    int exists = stat(path, &st) == 0;
    if (!exists && errno != ENOENT)
        return -1;
    if (exists) {
        if (remove(backup) && errno != ENOENT)
            return -1;
        if (rename(path, backup))
            return -1;
    }
    if (rename(temporary, path)) {
        int error = errno;
        if (exists)
            rename(backup, path);
        errno = error;
        return -1;
    }
    if (exists)
        remove(backup);
    return 0;
}
