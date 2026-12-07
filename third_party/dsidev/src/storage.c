/* SPDX-License-Identifier: MIT */
#include "ddev_storage.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
static int backup_name(const char *path, char backup[280]) {
    if (strlen(path) > 260)
        return ENAMETOOLONG;
    strcpy(backup, path);
    strcat(backup, ".old.ddev");
    return 0;
}
int ddev_restore(const char *target) {
    struct stat st;
    if (!stat(target, &st))
        return 0;
    if (errno != ENOENT)
        return errno;
    char backup[280];
    int rc = backup_name(target, backup);
    if (rc)
        return rc;
    if (stat(backup, &st))
        return errno == ENOENT ? 0 : errno;
    if (!S_ISREG(st.st_mode))
        return EINVAL;
    return rename(backup, target) ? errno : 0;
}
int ddev_replace(const char *temporary, const char *target) {
    int rc = ddev_restore(target);
    if (rc)
        return rc;
    if (!rename(temporary, target))
        return 0;
    if (errno != EEXIST && errno != ENOTEMPTY)
        return errno;
    char backup[280];
    rc = backup_name(target, backup);
    if (rc)
        return rc;
    struct stat st;
    if (stat(target, &st))
        return errno;
    if (!S_ISREG(st.st_mode))
        return EISDIR;
    if (remove(backup) && errno != ENOENT)
        return errno;
    if (rename(target, backup))
        return errno;
    if (rename(temporary, target)) {
        rc = errno;
        (void)rename(backup, target); /* Recovery also retries this on the next access. */
        return rc;
    }
    /* Replacement is committed. A stale backup can be cleaned on the next replacement. */
    (void)remove(backup);
    return 0;
}
