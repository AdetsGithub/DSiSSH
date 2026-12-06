#include "ed25519_key.h"
#include "monocypher-ed25519.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static int cancel(void *context) {
    (void)context;
    return 1;
}
int main(void) {
    Ed25519Key key;
    char error[256];
    unsigned char sig[64];
    assert(!ed25519_key_load("local/test-client-ed25519", &key, error, sizeof error));
    crypto_ed25519_sign(sig, key.secret, (const unsigned char *)"test", 4);
    assert(!crypto_ed25519_check(sig, key.public_blob + 19, (const unsigned char *)"test", 4));
    assert(crypto_ed25519_check(sig, key.public_blob + 19, (const unsigned char *)"fail", 4));
    ed25519_key_wipe(&key);
    assert(!ed25519_key_load("local/test-client-ed25519-zero-pad", &key, error, sizeof error));
    ed25519_key_wipe(&key);
    unsigned char zero[sizeof key] = {0};
    assert(!memcmp(&key, zero, sizeof key));
    assert(ed25519_key_load("local/nonexistent-ed-key", &key, error, sizeof error) < 0);
    assert(ed25519_key_load("local/test-client-key", &key, error, sizeof error) == 1);
    for (int i = 0; i < 2; i++) {
        const char *path = i ? "local/test-client-ed25519-cbc" : "local/test-client-ed25519-ctr";
        uint8_t public_blob[51];
        assert(ed25519_key_inspect(path, public_blob, error, sizeof error) == 2);
        assert(ed25519_key_load(path, &key, error, sizeof error) == 2);
        assert(!memcmp(&key, zero, sizeof key));
        assert(ed25519_key_unlock(path, "wrong", &key, NULL, NULL, error, sizeof error) == 2);
        assert(!memcmp(&key, zero, sizeof key));
        assert(ed25519_key_unlock(path, "test-passphrase", &key, cancel, NULL, error,
                                  sizeof error) == -1);
        assert(!memcmp(&key, zero, sizeof key));
        assert(!ed25519_key_unlock(path, "test-passphrase", &key, NULL, NULL, error, sizeof error));
        assert(!memcmp(key.public_blob, public_blob, sizeof public_blob));
        crypto_ed25519_sign(sig, key.secret, (const unsigned char *)"test", 4);
        assert(!crypto_ed25519_check(sig, key.public_blob + 19, (const unsigned char *)"test", 4));
        ed25519_key_wipe(&key);
    }
    FILE *f = fopen("local/invalid-ed-key", "w");
    assert(f);
    fputs("-----BEGIN OPENSSH PRIVATE KEY-----\nAAAA\n-----END OPENSSH PRIVATE KEY-----\n", f);
    fclose(f);
    assert(ed25519_key_load("local/invalid-ed-key", &key, error, sizeof error) < 0);
    assert(!memcmp(&key, zero, sizeof key));
    remove("local/invalid-ed-key");
    puts("Ed25519: OpenSSH key load, signature verification, malformed input and secret wiping "
         "passed");
}
