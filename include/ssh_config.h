#ifndef DSISSH_SSH_CONFIG_H
#define DSISSH_SSH_CONFIG_H
#include "ssh_client.h"
#define SSH_IDENTITIES 12
#define SSH_ROUTE_HOPS 4
#define SSH_CONFIG_HOSTS 32
typedef struct {
    SshProfile profile;
    char alias[SSH_HOST_MAX], jump[SSH_HOST_MAX];
    char identities[SSH_IDENTITIES][SSH_KEY_MAX];
    int identity_count, identities_only, explicit_identities;
} SshEndpoint;
typedef struct {
    SshEndpoint endpoint[SSH_ROUTE_HOPS];
    int count;
} SshRoute;
typedef int (*SshProbe)(void *, const char *, unsigned, unsigned);
/* Supports the directives used by the imported config. Unknown active rules
 * fail explicitly. Match exec only accepts a bounded nc TCP probe, never a shell. */
int ssh_config_hosts(const char *path, char aliases[][SSH_HOST_MAX], int max);
int ssh_config_route(const char *path, const char *ssh_dir, const char *default_user,
                     const char *alias, SshProbe probe, void *context, SshRoute *route, char *error,
                     size_t size);
int ssh_run_route(const SshRoute *, const char *, const char *, const SshHooks *, const char *,
                  char *, size_t);
int ssh_probe_tcp(void *, const char *, unsigned, unsigned);
#endif
