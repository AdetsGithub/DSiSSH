/* SPDX-License-Identifier: MIT */
#ifndef DDEV_CRYPTO_H
#define DDEV_CRYPTO_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    uint32_t h[8];
    uint64_t bytes;
    uint8_t block[64];
} DdevSha;
void ddev_sha_init(DdevSha *s);
void ddev_sha_update(DdevSha *s, const void *data, size_t n);
void ddev_sha_final(DdevSha *s, uint8_t out[32]);
void ddev_hmac(const uint8_t key[32], const char *domain, const void *a, size_t an, const void *b,
               size_t bn, uint8_t out[32]);
int ddev_equal(const uint8_t *a, const uint8_t *b, size_t n);
uint32_t ddev_u32(const uint8_t *p);
void ddev_put32(uint8_t *p, uint32_t v);
#ifdef __cplusplus
}
#endif
#endif
