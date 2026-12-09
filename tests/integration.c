#define _POSIX_C_SOURCE 200809L
#include "ssh_client.h"
#include "ssh_config.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
typedef struct {
    int accept, asked, auth, input_sent;
    unsigned start, cancel_after, virtual_elapsed, advance_per_tick;
    char out[32768];
    size_t used;
    const char *send;
    int interrupt_test;
    int credential_mode, credential_calls, keyboard_challenges;
    int let_login_expire, reconnects, password_reconnects;
    int cooling_down, cooldowns;
} Test;
static uint32_t ms(void *ctx) {
    Test *t = ctx;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000) +
           (t ? t->virtual_elapsed : 0);
}
static int tick(void *ctx) {
    Test *t = ctx;
    struct timespec ts = {0, 1000000};
    nanosleep(&ts, NULL);
    t->virtual_elapsed += t->advance_per_tick;
    if (t->cooling_down)
        t->virtual_elapsed += 1000;
    return ms(NULL) - t->start > (t->cancel_after ? t->cancel_after : 15000) ? -1 : 0;
}
static void status(void *ctx, const char *s) {
    Test *t = ctx;
    if (strstr(s, "Authenticating password challenge"))
        t->keyboard_challenges++;
    if (strstr(s, "Authenticating"))
        t->auth++;
    if (strstr(s, "Reconnecting after key unlock"))
        t->reconnects++;
    if (strstr(s, "Reconnecting before password"))
        t->password_reconnects++;
    t->cooling_down = strstr(s, "Retrying in 15 seconds") != NULL;
    t->cooldowns += t->cooling_down;
}
static int trust(void *ctx, const char *host, const char *fp) {
    Test *t = ctx;
    assert(!strcmp(host, "127.0.0.1") || !strcmp(host, "localhost"));
    FILE *f = fopen("local/expected-fingerprint", "r");
    assert(f);
    char expected[128];
    assert(fgets(expected, sizeof expected, f));
    fclose(f);
    expected[strcspn(expected, "\r\n")] = 0;
    assert(!strcmp(fp, expected));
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
    const char *ready = t->interrupt_test == 2 ? "RAW_READY\r\n" : "INT_READY\r\n";
    if (t->interrupt_test && t->input_sent == 1 && strstr(t->out, ready)) {
        assert(n > 0);
        s[0] = 3;
        t->input_sent = 2;
        return 1;
    }
    if (!t->send || t->input_sent)
        return 0;
    size_t len = strlen(t->send);
    assert(len <= n);
    memcpy(s, t->send, len);
    t->input_sent = 1;
    return (int)len;
}
static int credential(void *ctx, const char *host, const char *user, const char *question, int echo,
                      char *response, size_t size) {
    Test *t = ctx;
    assert(host[0] && user[0] && question[0] && !echo);
    t->credential_calls++;
    if (t->let_login_expire == t->credential_calls) {
        struct timespec delay = {3, 0};
        nanosleep(&delay, NULL);
    }
    if (t->credential_mode == 3)
        return 0;
    if (strstr(question, "Private-key passphrase")) {
        const char *passphrase =
            t->credential_mode == 2 || (t->credential_mode == 4 && t->credential_calls == 1)
                ? "wrong-passphrase"
                : "test-passphrase";
        snprintf(response, size, "%s", passphrase);
        return 1;
    }
    const char *password =
        (t->credential_mode == 2 || (t->credential_mode == 5 && t->credential_calls == 1))
            ? "wrong-password"
        : !strcmp(user, "dsisshdest") ? "destination-test-only"
                                      : "dsissh-test-only";
    snprintf(response, size, "%s", password);
    return 1;
}
static int run(SshProfile *p, const char *secret, const char *path, Test *t, const char *cmd,
               char *error) {
    t->start = ms(NULL);
    SshHooks h = {tick, ms, status, trust, output, input, t, t->credential_mode ? credential : NULL,
                  NULL};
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
    t = (Test){.send = "printf 'PTY_OK %s\\n' \"$TERM\"; stty size; exit\r"};
    rc = run(&p, "", path, &t, NULL, error);
    if (rc)
        fprintf(stderr, "PTY failed: %s\n", error);
    assert(rc == 0 && strstr(t.out, "PTY_OK xterm\r\n") && strstr(t.out, "24 32"));
    t = (Test){.interrupt_test = 1,
               .send =
                   "trap 'printf \"INT_CAUGHT\\n\"; exit' INT; printf 'INT_READY\\n'; sleep 30\r"};
    rc = run(&p, "", path, &t, NULL, error);
    if (rc || t.input_sent != 2 || !strstr(t.out, "INT_CAUGHT\r\n"))
        fprintf(stderr, "PTY interrupt failed: rc=%d sent=%d %s\n%s\n", rc, t.input_sent, error,
                t.out);
    assert(rc == 0 && t.input_sent == 2 && strstr(t.out, "INT_CAUGHT\r\n"));
    t = (Test){.interrupt_test = 2,
               .send = "stty -isig -icanon -echo min 1 time 0; printf 'RAW_READY\\n'; "
                       "od -An -tx1 -N1; stty sane; exit\r"};
    rc = run(&p, "", path, &t, NULL, error);
    if (rc || !strstr(t.out, " 03\r\n"))
        fprintf(stderr, "Raw PTY Ctrl+C failed: %s\n%s\n", error, t.out);
    assert(rc == 0 && t.input_sent == 2 && strstr(t.out, " 03\r\n"));
    strcpy(p.key, "local/test-client-ed25519");
    t = (Test){0};
    rc = run(&p, "", path, &t, "printf ED25519_OK", error);
    if (rc)
        fprintf(stderr, "Ed25519 login failed: %s\n", error);
    assert(!rc && strstr(t.out, "ED25519_OK"));
    strcpy(p.key, "local/test-client-ed25519-ctr");
    t = (Test){0};
    assert(!run(&p, "test-passphrase", path, &t, "printf ENCRYPTED_ED_OK", error));
    assert(strstr(t.out, "ENCRYPTED_ED_OK"));
    t = (Test){.credential_mode = 4};
    assert(!run(&p, "", path, &t, "true", error) && t.credential_calls == 2);
    t = (Test){.credential_mode = 2};
    assert(run(&p, "", path, &t, "true", error) < 0 && t.credential_calls == 3 &&
           strstr(error, "passphrase"));
    t = (Test){.credential_mode = 3};
    assert(run(&p, "", path, &t, "true", error) < 0 && t.credential_calls == 1 &&
           strstr(error, "cancelled"));
    strcpy(p.key, "local/test-client-ed25519");
    SshRoute *route = calloc(1, sizeof *route);
    assert(route);
    route->count = 2;
    route->endpoint[0].profile = p;
    route->endpoint[1].profile = p;
    /* Wrong identity before the accepted one exercises key-list fallback. */
    route->endpoint[1].identity_count = 2;
    strcpy(route->endpoint[1].identities[0], "local/test-bad-server");
    strcpy(route->endpoint[1].identities[1], "local/test-client-ed25519");
    t = (Test){0};
    t.start = ms(NULL);
    SshHooks jump_hooks = {tick, ms, status, trust, output, input, &t, credential, NULL};
    rc = ssh_run_route(route, "", path, &jump_hooks, "printf PROXYJUMP_OK", error, sizeof error);
    if (rc)
        fprintf(stderr, "ProxyJump failed: %s\n", error);
    assert(!rc && strstr(t.out, "PROXYJUMP_OK"));
    /* Encrypted identities prompt separately after checking each hop's host key. */
    strcpy(route->endpoint[0].profile.key, "local/test-client-ed25519-ctr");
    strcpy(route->endpoint[1].identities[1], "local/test-client-ed25519-cbc");
    t = (Test){.credential_mode = 1};
    t.start = ms(NULL);
    assert(!ssh_run_route(route, "", path, &jump_hooks, "printf ENCRYPTED_JUMP_OK", error,
                          sizeof error));
    assert(t.credential_calls == 2 && strstr(t.out, "ENCRYPTED_JUMP_OK"));
    strcpy(route->endpoint[1].identities[1], "local/test-client-ed25519");
    /* Rejected gateway key falls back to its password; target keeps key auth. */
    strcpy(route->endpoint[0].profile.key, "local/test-bad-server");
    t = (Test){.credential_mode = 1};
    t.start = ms(NULL);
    rc = ssh_run_route(route, "", path, &jump_hooks, "printf GATEWAY_PASSWORD_OK", error,
                       sizeof error);
    if (rc)
        fprintf(stderr, "Gateway password fallback failed: %s\n", error);
    assert(!rc && t.credential_calls == 1 && strstr(t.out, "GATEWAY_PASSWORD_OK"));
    /* Each hop independently asks for credentials, using different users/passwords. */
    route->endpoint[1].identity_count = 0;
    strcpy(route->endpoint[1].profile.key, "local/test-bad-server");
    strcpy(route->endpoint[1].profile.user, "dsisshdest");
    t = (Test){.credential_mode = 1};
    t.start = ms(NULL);
    rc =
        ssh_run_route(route, "", path, &jump_hooks, "printf TWO_PASSWORDS_OK", error, sizeof error);
    if (rc)
        fprintf(stderr, "Separate hop passwords failed: %s\n", error);
    assert(!rc && t.credential_calls == 2 && strstr(t.out, "TWO_PASSWORDS_OK"));
    free(route);
    strcpy(p.key, "local/test-bad-server");
    t = (Test){.credential_mode = 1};
    rc = run(&p, "", path, &t, "printf DIRECT_FALLBACK_OK", error);
    assert(!rc && t.credential_calls == 1 && strstr(t.out, "DIRECT_FALLBACK_OK"));
    t = (Test){.credential_mode = 2};
    assert(run(&p, "", path, &t, "true", error) < 0 && t.credential_calls == 3 &&
           strstr(error, "Password rejected"));
    t = (Test){.credential_mode = 3};
    assert(run(&p, "", path, &t, "true", error) < 0 && t.credential_calls == 1 &&
           strstr(error, "cancelled"));
    p.port = 2225;
    t = (Test){.credential_mode = 1, .accept = 1};
    rc = run(&p, "", path, &t, "printf KEYBOARD_PASSWORD_OK", error);
    if (rc)
        fprintf(stderr, "Keyboard-interactive fallback failed: %s\n", error);
    assert(!rc && t.credential_calls == 1 && strstr(t.out, "KEYBOARD_PASSWORD_OK"));
    t = (Test){.credential_mode = 3};
    assert(run(&p, "", path, &t, "true", error) < 0 && t.credential_calls == 1 &&
           strstr(error, "cancelled"));
    p.port = 2226;
    t = (Test){.credential_mode = 1, .accept = 1};
    assert(!run(&p, "", path, &t, "printf BOTH_METHODS_OK", error));
    assert(t.keyboard_challenges == 1 && t.credential_calls == 1 &&
           strstr(t.out, "BOTH_METHODS_OK"));
    t = (Test){.credential_mode = 5};
    assert(!run(&p, "", path, &t, "printf CHALLENGE_FALLBACK_OK", error));
    assert(t.keyboard_challenges == 1 && t.credential_calls == 2 &&
           strstr(t.out, "CHALLENGE_FALLBACK_OK"));
    /* sshd expires the connection while the credential prompt is open. */
    p.port = 2230;
    p.key[0] = 0;
    t = (Test){.credential_mode = 1, .accept = 1, .let_login_expire = 1};
    assert(run(&p, "", path, &t, "true", error) < 0);
    if (t.credential_calls != 1 || !strstr(error, "Keyboard-interactive authentication"))
        fprintf(stderr, "Expired challenge prompted %d times: %s\n", t.credential_calls, error);
    assert(t.credential_calls == 1 && strstr(error, "Keyboard-interactive authentication"));
    p.port = 2232;
    strcpy(p.key, "local/test-client-ed25519-ctr");
    t = (Test){.credential_mode = 1, .accept = 1, .let_login_expire = 2};
    rc = run(&p, "", path, &t, "printf RECONNECTED_PASSWORD_OK", error);
    if (rc)
        fprintf(stderr, "Reconnecting before account password failed: %s\n", error);
    assert(!rc && t.password_reconnects == 1 && t.credential_calls == 2 && t.asked == 1 &&
           strstr(t.out, "RECONNECTED_PASSWORD_OK"));
    route = calloc(1, sizeof *route);
    assert(route);
    route->count = 2;
    route->endpoint[0].profile = p;
    strcpy(route->endpoint[0].alias, "gateway");
    route->endpoint[1].profile = p;
    route->endpoint[1].profile.port = 2222;
    strcpy(route->endpoint[1].profile.key, "local/test-client-key");
    t = (Test){.credential_mode = 1};
    t.start = ms(NULL);
    assert(!ssh_run_route(route, "", path, &jump_hooks, "printf RECONNECTED_GATEWAY_OK", error,
                          sizeof error));
    assert(t.password_reconnects == 1 && t.credential_calls == 2 &&
           strstr(t.out, "RECONNECTED_GATEWAY_OK"));
    route->endpoint[1].profile.port = 2223;
    t = (Test){.credential_mode = 1};
    t.start = ms(NULL);
    assert(ssh_run_route(route, "", path, &jump_hooks, "true", error, sizeof error) < 0);
    assert(t.credential_calls == 2 && strstr(error, "gateway: ProxyJump to 127.0.0.1:2223") &&
           strstr(error, "connect failed"));
    free(route);
    p.port = 2233;
    t = (Test){.credential_mode = 1, .accept = 1};
    rc = run(&p, "", path, &t, "printf RECONNECTED_AFTER_REFUSAL_OK", error);
    if (rc)
        fprintf(stderr, "Delayed reconnect failed: %s\n", error);
    assert(!rc && t.password_reconnects == 1 && t.cooldowns == 1 && t.virtual_elapsed >= 14000 &&
           t.credential_calls == 2 && t.asked == 1 &&
           strstr(t.out, "RECONNECTED_AFTER_REFUSAL_OK"));
    p.port = 2231;
    strcpy(p.key, "local/test-client-ed25519-ctr");
    t = (Test){.credential_mode = 1, .accept = 1, .let_login_expire = 1};
    rc = run(&p, "", path, &t, "printf RECONNECTED_KEY_OK", error);
    if (rc)
        fprintf(stderr, "Reconnecting after key unlock failed: %s\n", error);
    assert(!rc && t.reconnects == 1 && t.credential_calls == 1 &&
           strstr(t.out, "RECONNECTED_KEY_OK"));
    route = calloc(1, sizeof *route);
    assert(route);
    route->count = 2;
    route->endpoint[0].profile = p;
    route->endpoint[0].profile.port = 2222;
    strcpy(route->endpoint[0].profile.key, "local/test-client-key");
    route->endpoint[1].profile = p;
    t = (Test){.credential_mode = 1, .let_login_expire = 1};
    t.start = ms(NULL);
    rc = ssh_run_route(route, "", path, &jump_hooks, "printf RECONNECTED_JUMP_OK", error,
                       sizeof error);
    if (rc)
        fprintf(stderr, "Reopening tunnel after key unlock failed: %s\n", error);
    assert(!rc && t.reconnects == 1 && t.credential_calls == 1 &&
           strstr(t.out, "RECONNECTED_JUMP_OK"));
    free(route);
    p.port = 2228;
    strcpy(p.key, "local/test-bad-server");
    t = (Test){.credential_mode = 1, .accept = 1};
    assert(run(&p, "", path, &t, "true", error) < 0);
    assert(!t.credential_calls && strstr(error, "127.0.0.1") &&
           strstr(error, "Too many authentication failures"));
    p.port = 2229;
    strcpy(p.key, "local/test-client-ed25519-ctr");
    t = (Test){.credential_mode = 1, .accept = 1};
    assert(!run(&p, "", path, &t, "printf PASSWORD_ONLY_OK", error));
    assert(t.credential_calls == 1 && strstr(t.out, "PASSWORD_ONLY_OK"));
    route = calloc(1, sizeof *route);
    assert(route);
    route->count = 2;
    route->endpoint[0].profile = p;
    route->endpoint[1].profile = p;
    route->endpoint[1].profile.port = 2222;
    t = (Test){.credential_mode = 1};
    t.start = ms(NULL);
    assert(!ssh_run_route(route, "", path, &jump_hooks, "printf PASSWORD_GATEWAY_JUMP_OK", error,
                          sizeof error));
    assert(t.credential_calls == 2 && strstr(t.out, "PASSWORD_GATEWAY_JUMP_OK"));
    free(route);
    p.port = 2227;
    strcpy(p.key, "local/test-client-ed25519-ctr");
    t = (Test){.credential_mode = 1, .accept = 1};
    assert(!run(&p, "", path, &t, "printf KEY_AND_PASSWORD_OK", error));
    assert(t.credential_calls == 2 && t.keyboard_challenges == 1 &&
           strstr(t.out, "KEY_AND_PASSWORD_OK"));
    route = calloc(1, sizeof *route);
    assert(route);
    route->count = 2;
    route->endpoint[0].profile = p;
    route->endpoint[1].profile = p;
    route->endpoint[1].profile.port = 2222;
    t = (Test){.credential_mode = 1};
    t.start = ms(NULL);
    assert(!ssh_run_route(route, "", path, &jump_hooks, "printf MFA_GATEWAY_JUMP_OK", error,
                          sizeof error));
    assert(t.credential_calls == 3 && t.keyboard_challenges == 1 &&
           strstr(t.out, "MFA_GATEWAY_JUMP_OK"));
    free(route);
    p.port = 2222;
    strcpy(p.key, "local/test-client-rsa");
    t = (Test){0};
    assert(run(&p, "wrong-passphrase", path, &t, "true", error) < 0);
    t = (Test){0};
    rc = run(&p, "test-passphrase", path, &t, "printf RSA_OK", error);
    if (rc)
        fprintf(stderr, "RSA failed: %s\n", error);
    assert(rc == 0 && strstr(t.out, "RSA_OK"));
    strcpy(p.host, "localhost");
    t = (Test){.accept = 1};
    assert(run(&p, "test-passphrase", path, &t, "true", error) == 0 && t.asked == 1);
    strcpy(p.host, "127.0.0.1");
    t = (Test){0};
    assert(run(&p, "test-passphrase", path, &t, "true", error) == 0 && t.asked == 0);
    FILE *f = fopen("local/test-bad-server.pub", "r");
    assert(f);
    char pub[2048];
    assert(fgets(pub, sizeof pub, f));
    fclose(f);
    f = fopen(path, "w");
    assert(f);
    fprintf(f, "[127.0.0.1]:2222 %s", pub);
    fclose(f);
    t = (Test){.accept = 1, .credential_mode = 1};
    assert(run(&p, "", path, &t, "true", error) < 0);
    assert(t.auth == 0 && t.asked == 0 && t.credential_calls == 0 &&
           strstr(error, "HOST KEY CHANGED"));
    p.port = 2223;
    t = (Test){0};
    assert(run(&p, "", path, &t, "true", error) < 0);
    assert(strstr(error, "TCP connection failed"));
    p.port = 2224;
    t = (Test){.cancel_after = 100};
    assert(run(&p, "", path, &t, "true", error) < 0 && strstr(error, "Cancelled"));
    t = (Test){.advance_per_tick = 10000};
    assert(run(&p, "", path, &t, "true", error) < 0 && strstr(error, "timed out"));
    puts("SSH: fingerprints, password, ECDSA, encrypted RSA, PTY, Ctrl+C signal/raw byte, stderr, "
         "FAT updates, refusal, "
         "cancellation and timeout passed");
    return 0;
}
