#ifndef DSISSH_OPENSSH_BCRYPT_H
#define DSISSH_OPENSSH_BCRYPT_H
#include <stddef.h>
#include <stdint.h>
/* OpenSSH bcrypt_pbkdf. progress may return nonzero to cancel. */
int openssh_bcrypt_pbkdf(const char *pass, const uint8_t *salt, size_t salt_len, uint8_t *key,
                         size_t key_len, unsigned rounds, int (*progress)(void *), void *context);
#endif
