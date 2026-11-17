/* Runs the production parser/key loader against the user's local files.
 * Emits counts only; never emits private-key bytes or signatures. */
#include "ed25519_key.h"
#include "ssh_config.h"
#include <stdio.h>
#include <stdlib.h>
static int probe(void *ctx, const char *ip, unsigned port, unsigned ms) {
    (void)ip;
    (void)port;
    (void)ms;
    return *(int *)ctx;
}
int main(int argc, char **argv) {
    if (argc < 5)
        return 2;
    char aliases[SSH_CONFIG_HOSTS][SSH_HOST_MAX], error[256];
    int count = ssh_config_hosts(argv[1], aliases, SSH_CONFIG_HOSTS);
    if (!count) {
        fprintf(stderr, "No SSH config aliases found\n");
        return 1;
    }
    SshRoute *r = calloc(1, sizeof *r);
    if (!r)
        return 1;
    for (int reachable = 0; reachable < 2; reachable++)
        for (int i = 0; i < count; i++) {
            if (ssh_config_route(argv[1], argv[2], argv[3], aliases[i], probe, &reachable, r, error,
                                 sizeof error)) {
                fprintf(stderr, "Alias %s: %s\n", aliases[i], error);
                free(r);
                return 1;
            }
        }
    free(r);
    for (int i = 4; i < argc; i++) {
        Ed25519Key key;
        if (ed25519_key_load(argv[i], &key, error, sizeof error)) {
            fprintf(stderr, "Identity audit failed: %s\n", error);
            return 1;
        }
        ed25519_key_wipe(&key);
    }
    printf("Audited %d config aliases (LAN reachable and fallback), %d Ed25519 identities\n", count,
           argc - 4);
    return 0;
}
