#ifndef DSISSH_STARTUP_LOG_H
#define DSISSH_STARTUP_LOG_H
#include <stddef.h>
#include <stdint.h>
typedef struct {
    char path[128], data[8192];
    size_t used;
    int writable, error, truncated;
} StartupLog;
int startup_log_init(StartupLog *log, const char *path);
void startup_log_append(StartupLog *log, uint32_t ms, const char *message);
int startup_log_flush(StartupLog *log);
#endif
