#ifndef DSISSH_ED25519_KEY_H
#define DSISSH_ED25519_KEY_H
#include <stddef.h>
#include <stdint.h>
typedef struct {
    uint8_t secret[64], public_blob[51];
} Ed25519Key;
/* 0 loaded, 1 different format, 2 needs/cannot unlock with passphrase, -1 invalid. */
int ed25519_key_load(const char *path, Ed25519Key *key, char *error, size_t size);
/* progress may return nonzero to cancel bcrypt derivation. */
int ed25519_key_unlock(const char *path, const char *passphrase, Ed25519Key *key,
                       int (*progress)(void *), void *context, char *error, size_t size);
/* Validate supported envelope and return embedded public key without decrypting.
 * Returns 0 for validated plaintext, 2 for an encrypted envelope. Encrypted
 * private/public consistency is checked only when unlocking on the console. */
int ed25519_key_inspect(const char *path, uint8_t public_blob[51], char *error, size_t size);
void ed25519_key_wipe(Ed25519Key *key);
#endif
