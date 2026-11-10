#define _POSIX_C_SOURCE 200809L
#include "ssh_client.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
typedef struct {
    int accept, asked, auth, input_sent;
    unsigned start;
    char out[32768];
    size_t used;
    const char *send;
} Test;
static uint32_t ms(void *ctx) {
    (void)ctx;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}
static int tick(void *ctx) {
    Test *t = ctx;
    struct timespec ts = {0, 1000000};
    nanosleep(&ts, NULL);
    return ms(NULL) - t->start > 15000 ? -1 : 0;
}
static void status(void *ctx, const char *s) {
    Test *t = ctx;
    if (strstr(s, "Authenticating"))
        t->auth++;
}
static int trust(void *ctx, const char *host, const char *fp) {
    Test *t = ctx;
    assert(!strcmp(host, "127.0.0.1"));
    assert(!strncmp(fp, "SHA256:", 7));
    t->asked++;
    return t->accept;
}
static void output(void *ctx, const char *s, size_t n) {
    Test *t = ctx;
    if (n > sizeof t->out - 1 - t->used)
        n = sizeof t->out - 1 - t->used;
    memcpy(t->out + t->used, s, n);
    t->used += n;
    t->out[t->used] = 0;
}
static int input(void *ctx, char *s, size_t n) {
    Test *t = ctx;
    if (!t->send || t->input_sent)
        return 0;
    size_t len = strlen(t->send);
    assert(len <= n);
    memcpy(s, t->send, len);
    t->input_sent = 1;
    return (int)len;
}
static int run(SshProfile *p, const char *secret, const char *path, Test *t, const char *cmd,
               char *error) {
    t->start = ms(NULL);
    SshHooks h = {tick, ms, status, trust, output, input, t};
    return ssh_run(p, secret, path, &h, cmd, error, 256);
}
int main(void) {
    SshProfile p = {.host = "127.0.0.1", .user = "dsisshtest", .port = 2222};
    char error[256];
    const char *path = "local/test-known-hosts";
    remove(path);
    Test t = {0};
    assert(run(&p, "dsissh-test-only", path, &t, "true", error) < 0);
    if (t.asked != 1 || t.auth != 0)
        fprintf(stderr, "Before trust: %s asked=%d auth=%d\n", error, t.asked, t.auth);
    assert(t.asked == 1 && t.auth == 0);
    assert(strstr(error, "not trusted"));
    t = (Test){.accept = 1};
    int rc =
        run(&p, "dsissh-test-only", path, &t, "printf DSISSH_OK; printf DSISSH_ERR >&2", error);
    if (rc)
        fprintf(stderr, "SSH failed: %s\n", error);
    assert(rc == 0);
    assert(t.asked == 1 && strstr(t.out, "DSISSH_OK") && strstr(t.out, "DSISSH_ERR"));
    t = (Test){0};
    assert(run(&p, "wrong-password", path, &t, "true", error) < 0);
    assert(t.asked == 0 && t.auth == 1);
    strcpy(p.key, "local/test-client-key");
    t = (Test){0};
    rc = run(&p, "", path, &t, "printf KEY_OK", error);
    if (rc)
        fprintf(stderr, "Key failed: %s\n", error);
    assert(rc == 0 && strstr(t.out, "KEY_OK"));
    t = (Test){.send = "printf 'PTY_OK\\n'; stty size; exit\r"};
    rc = run(&p, "", path, &t, NULL, error);
    if (rc)
        fprintf(stderr, "PTY failed: %s\n", error);
    assert(rc == 0 && strstr(t.out, "PTY_OK") && strstr(t.out, "24 32"));
    strcpy(p.key, "local/test-client-rsa");
    t = (Test){0};
    assert(run(&p, "wrong-passphrase", path, &t, "true", error) < 0);
    t = (Test){0};
    rc = run(&p, "test-passphrase", path, &t, "printf RSA_OK", error);
    if (rc)
        fprintf(stderr, "RSA failed: %s\n", error);
    assert(rc == 0 && strstr(t.out, "RSA_OK"));
    FILE *f = fopen("local/test-bad-server.pub", "r");
    assert(f);
    char pub[2048];
    assert(fgets(pub, sizeof pub, f));
    fclose(f);
    f = fopen(path, "w");
    assert(f);
    fprintf(f, "[127.0.0.1]:2222 %s", pub);
    fclose(f);
    t = (Test){.accept = 1};
    assert(run(&p, "", path, &t, "true", error) < 0);
    assert(t.auth == 0 && t.asked == 0 && strstr(error, "HOST KEY CHANGED"));
    p.port = 2223;
    t = (Test){0};
    assert(run(&p, "", path, &t, "true", error) < 0);
    assert(strstr(error, "TCP connection failed"));
    puts("SSH: rejected unknown/changed keys; password, key, PTY, stderr and refusal passed");
    return 0;
}
