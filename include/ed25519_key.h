#ifndef DSISSH_ED25519_KEY_H
#define DSISSH_ED25519_KEY_H
#include <stddef.h>
#include <stdint.h>
typedef struct {
    uint8_t secret[64], public_blob[51];
} Ed25519Key;
/* 0 loaded, 1 different key format, -1 malformed/encrypted/unreadable. */
int ed25519_key_load(const char *path, Ed25519Key *key, char *error, size_t size);
void ed25519_key_wipe(Ed25519Key *key);
#endif
