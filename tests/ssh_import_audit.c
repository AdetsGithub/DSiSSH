/* Runs the production parser/key loader against the user's local files.
 * Emits counts only; never emits private-key bytes or signatures. */
#include "ed25519_key.h"
#include "ssh_config.h"
#include <mbedtls/base64.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int probe(void *ctx, const char *ip, unsigned port, unsigned ms) {
    (void)ip;
    (void)port;
    (void)ms;
    return *(int *)ctx;
}
int main(int argc, char **argv) {
    if (argc < 6 || strcmp(argv[1], "--encrypted-only")) {
        fprintf(stderr, "Expected --encrypted-only CONFIG DIRECTORY USER IDENTITY...\n");
        return 2;
    }
    const char *config = argv[2], *directory = argv[3], *user = argv[4];
    char aliases[SSH_CONFIG_HOSTS][SSH_HOST_MAX], error[256];
    int count = ssh_config_hosts(config, aliases, SSH_CONFIG_HOSTS);
    if (!count) {
        fprintf(stderr, "No SSH config aliases found\n");
        return 1;
    }
    SshRoute *r = calloc(1, sizeof *r);
    if (!r)
        return 1;
    for (int reachable = 0; reachable < 2; reachable++)
        for (int i = 0; i < count; i++) {
            if (ssh_config_route(config, directory, user, aliases[i], probe, &reachable, r, error,
                                 sizeof error)) {
                fprintf(stderr, "Alias %s: %s\n", aliases[i], error);
                free(r);
                return 1;
            }
        }
    free(r);
    for (int i = 5; i < argc; i++) {
        uint8_t public_blob[51], companion[51];
        int rc = ed25519_key_inspect(argv[i], public_blob, error, sizeof error);
        const char *name = strrchr(argv[i], '/');
        name = name ? name + 1 : argv[i];
        if (rc != 2) {
            if (rc == 0)
                fprintf(stderr,
                        "Identity %s is unencrypted. Set a passphrase with ssh-keygen -p "
                        "before importing.\n",
                        name);
            else
                fprintf(stderr, "Identity %s: %s\n", name,
                        rc == 1 ? "Expected an OpenSSH Ed25519 key" : error);
            return 1;
        }
        char path[1024], type[32], encoded[128];
        if (snprintf(path, sizeof path, "%s.pub", argv[i]) >= (int)sizeof path)
            return 1;
        FILE *pub = fopen(path, "r");
        int fields = pub ? fscanf(pub, "%31s %127s", type, encoded) : 0;
        if (pub)
            fclose(pub);
        size_t length = 0;
        if (fields != 2 || strcmp(type, "ssh-ed25519") ||
            mbedtls_base64_decode(companion, sizeof companion, &length, (const uint8_t *)encoded,
                                  strlen(encoded)) ||
            length != sizeof public_blob || memcmp(companion, public_blob, sizeof public_blob)) {
            fprintf(stderr, "Identity %s: public companion missing or mismatched\n", name);
            return 1;
        }
    }
    printf("Audited %d config aliases (LAN reachable and fallback), %d Ed25519 envelopes/public "
           "companions (encrypted secrets checked on unlock)\n",
           count, argc - 5);
    return 0;
}
