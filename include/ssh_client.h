#ifndef DSISSH_SSH_CLIENT_H
#define DSISSH_SSH_CLIENT_H
#include <stddef.h>
#include <stdint.h>
#define SSH_HOST_MAX 128
#define SSH_USER_MAX 64
#define SSH_KEY_MAX 192
typedef struct {
    char host[SSH_HOST_MAX], user[SSH_USER_MAX], key[SSH_KEY_MAX];
    unsigned port;
} SshProfile;
typedef struct {
    /* tick returns -1 to cancel, otherwise yields briefly and services UI. */
    int (*tick)(void *);
    uint32_t (*milliseconds)(void *);
    void (*status)(void *, const char *);
    int (*trust)(void *, const char *, const char *);
    void (*output)(void *, const char *, size_t);
    /* input returns queued bytes, 0 for none, -1 to disconnect. */
    int (*input)(void *, char *, size_t);
    void *context;
    /* Optional per-host authentication prompt. Return 1 for a response, 0 to
     * cancel. Passwords stay in memory and are never shared between hops. */
    int (*credential)(void *, const char *host, const char *user, const char *question, int echo,
                      char *response, size_t size);
    /* Optional diagnostic sink for locally generated, credential-free messages. */
    void (*trace)(void *, const char *message);
} SshHooks;
/* password is either a login password or private-key passphrase. */
int ssh_run(const SshProfile *, const char *password, const char *known_hosts, const SshHooks *,
            const char *command, char *error, size_t error_size);
int profiles_load(const char *, SshProfile *, int);
int profiles_save(const char *, const SshProfile *, int);
int profile_valid(const SshProfile *);
#endif
