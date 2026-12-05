#include "startup_log.h"
#include "build_info.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
int startup_log_init(StartupLog *log, const char *path) {
    memset(log, 0, sizeof *log);
    if (snprintf(log->path, sizeof log->path, "%s", path) >= (int)sizeof log->path) {
        log->error = ENAMETOOLONG;
        return -1;
    }
    FILE *file = fopen(path, "w");
    if (!file) {
        log->error = errno ? errno : EIO;
        return -1;
    }
    int failed =
        fputs("DSiSSH " DSISSH_BUILD "; trace checkpoints are saved during connection attempts.\n",
              file) < 0;
    if (fclose(file))
        failed = 1;
    if (failed) {
        log->error = errno ? errno : EIO;
        return -1;
    }
    log->writable = 1;
    return 0;
}
void startup_log_append(StartupLog *log, uint32_t ms, const char *message) {
    if (log->truncated)
        return;
    size_t space = sizeof log->data - log->used;
    int n = snprintf(log->data + log->used, space, "%lu ms: %s\n", (unsigned long)ms, message);
    if (n < 0 || (size_t)n >= space) {
        log->truncated = 1;
        return;
    }
    log->used += (size_t)n;
}
int startup_log_flush(StartupLog *log) {
    /* Disabled means disabled: never retry filesystem operations after failure. */
    if (!log->writable)
        return -1;
    FILE *file = fopen(log->path, "a");
    if (!file) {
        log->writable = 0;
        log->error = errno ? errno : EIO;
        return -1;
    }
    int failed = fwrite(log->data, 1, log->used, file) != log->used;
    if (log->truncated && fputs("Trace buffer full.\n", file) < 0)
        failed = 1;
    if (fclose(file))
        failed = 1;
    if (failed) {
        log->writable = 0;
        log->error = errno ? errno : EIO;
        return -1;
    }
    log->used = 0;
    return 0;
}
