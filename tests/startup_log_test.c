#include "startup_log.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
static StartupLog log_data;
static StartupLog snapshot;
int main(void) {
    const char *dir = "local/log-test-parent", *path = "local/log-test-parent/startup.log";
    remove(path);
    rmdir(dir);
    assert(startup_log_init(&log_data, path) < 0 && log_data.error != 0);
    startup_log_append(&log_data, 12, "hardware ready");
    assert(strstr(log_data.data, "12 ms: hardware ready"));
    assert(mkdir(dir, 0700) == 0);
    assert(startup_log_flush(&log_data) < 0 && access(path, F_OK) != 0);
    assert(startup_log_init(&log_data, path) == 0);
    startup_log_append(&log_data, 15, "association started");
    FILE *file = fopen(path, "r");
    assert(file);
    char buf[512] = {0};
    fread(buf, 1, sizeof buf - 1, file);
    fclose(file);
    assert(!strstr(buf, "association started")); /* append performs no I/O */
    assert(startup_log_flush(&log_data) == 0);
    file = fopen(path, "r");
    assert(file);
    memset(buf, 0, sizeof buf);
    fread(buf, 1, sizeof buf - 1, file);
    fclose(file);
    assert(strstr(buf, "15 ms: association started"));
    /* The background writer owns a copy while the UI collects the next batch. */
    startup_log_append(&log_data, 20, "scan checkpoint one");
    snapshot = log_data;
    log_data.used = 0;
    startup_log_append(&log_data, 25, "scan checkpoint two");
    assert(startup_log_flush(&snapshot) == 0);
    assert(strstr(log_data.data, "scan checkpoint two"));
    assert(startup_log_flush(&log_data) == 0);
    file = fopen(path, "r");
    assert(file);
    memset(buf, 0, sizeof buf);
    fread(buf, 1, sizeof buf - 1, file);
    fclose(file);
    assert(strstr(buf, "scan checkpoint one"));
    assert(strstr(buf, "scan checkpoint two"));
    assert(!strstr(strstr(buf, "scan checkpoint one") + 1, "scan checkpoint one"));
    for (int i = 0; i < 1000; i++)
        startup_log_append(&log_data, 20, "bounded trace buffer");
    assert(log_data.truncated && log_data.used < sizeof log_data.data);
    remove(path);
    rmdir(dir);
    puts("startup log: disabled means no retries; buffered writes and bounds passed");
    return 0;
}
