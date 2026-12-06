/* $OpenBSD: bcrypt_pbkdf.c,v 1.4 2013/07/29 00:55:53 tedu Exp $ */
/*
 * Copyright (C) Ted Unangst <tedu@openbsd.org>
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 *
 * SPDX-License-Identifier: MIT
 */

/* Adapted from the pinned libssh2 bcrypt_pbkdf.c: Monocypher SHA-512,
 * cancellable rounds and wiping of all intermediate key material.
 * Blowfish is included unchanged from that same pinned dependency. */
#include "openssh_bcrypt.h"
#include "monocypher-ed25519.h"
#include "monocypher.h"
#include <stdlib.h>
#include <string.h>
#define LIBSSH2_BCRYPT_PBKDF_C
#include "../third_party/libssh2/src/blowfish.c"
#define SHA512_DIGEST_LENGTH 64

/*
 * pkcs #5 pbkdf2 implementation using the "bcrypt" hash
 *
 * The bcrypt hash function is derived from the bcrypt password hashing
 * function with the following modifications:
 * 1. The input password and salt are preprocessed with SHA512.
 * 2. The output length is expanded to 256 bits.
 * 3. Subsequently the magic string to be encrypted is lengthened and modified
 *    to "OxychromaticBlowfishSwatDynamite"
 * 4. The hash function is defined to perform 64 rounds of initial state
 *    expansion. (More rounds are performed by iterating the hash.)
 *
 * Note that this implementation pulls the SHA512 operations into the caller
 * as a performance optimization.
 *
 * One modification from official pbkdf2. Instead of outputting key material
 * linearly, we mix it. pbkdf2 has a known weakness where if one uses it to
 * generate (i.e.) 512 bits of key material for use as two 256 bit keys, an
 * attacker can merely run once through the outer loop below, but the user
 * always runs it twice. Shuffling output bytes requires computing the
 * entirety of the key material to assemble any subkey. This is something a
 * wise caller could do; we just do it for you.
 */

#define BCRYPT_BLOCKS 8
#define BCRYPT_HASHSIZE (BCRYPT_BLOCKS * 4)

static void bcrypt_hash(uint8_t *sha2pass, uint8_t *sha2salt, uint8_t *out) {
    blf_ctx state;
    uint8_t ciphertext[BCRYPT_HASHSIZE] = {'O', 'x', 'y', 'c', 'h', 'r', 'o', 'm', 'a', 't', 'i',
                                           'c', 'B', 'l', 'o', 'w', 'f', 'i', 's', 'h', 'S', 'w',
                                           'a', 't', 'D', 'y', 'n', 'a', 'm', 'i', 't', 'e'};
    uint32_t cdata[BCRYPT_BLOCKS];
    int i;
    uint16_t j;
    uint16_t shalen = SHA512_DIGEST_LENGTH;

    /* key expansion */
    Blowfish_initstate(&state);
    Blowfish_expandstate(&state, sha2salt, shalen, sha2pass, shalen);
    for (i = 0; i < 64; i++) {
        Blowfish_expand0state(&state, sha2salt, shalen);
        Blowfish_expand0state(&state, sha2pass, shalen);
    }

    /* encryption */
    j = 0;
    for (i = 0; i < BCRYPT_BLOCKS; i++)
        cdata[i] = Blowfish_stream2word(ciphertext, sizeof(ciphertext), &j);
    for (i = 0; i < 64; i++)
        blf_enc(&state, cdata, BCRYPT_BLOCKS / 2);

    /* copy out */
    for (i = 0; i < BCRYPT_BLOCKS; i++) {
        out[4 * i + 3] = (uint8_t)((cdata[i] >> 24) & 0xff);
        out[4 * i + 2] = (cdata[i] >> 16) & 0xff;
        out[4 * i + 1] = (cdata[i] >> 8) & 0xff;
        out[4 * i + 0] = cdata[i] & 0xff;
    }

    /* zap */
    crypto_wipe(ciphertext, sizeof(ciphertext));
    crypto_wipe(cdata, sizeof(cdata));
    crypto_wipe(&state, sizeof(state));
}

int openssh_bcrypt_pbkdf(const char *pass, const uint8_t *salt, size_t salt_len, uint8_t *key,
                         size_t key_len, unsigned rounds, int (*progress)(void *), void *context) {
    uint8_t sha_pass[64] = {0}, sha_salt[64] = {0}, out[32] = {0}, tmp[32] = {0};
    int result = -1;
    if (!pass || !pass[0] || !salt_len || salt_len > 1024 || !key_len || key_len > 1024 ||
        !rounds || rounds > 1024)
        return -1;
    uint8_t *count_salt = calloc(1, salt_len + 4);
    if (!count_salt)
        return -1;
    memcpy(count_salt, salt, salt_len);
    crypto_sha512(sha_pass, (const uint8_t *)pass, strlen(pass));
    size_t stride = (key_len + 31) / 32;
    size_t amt = (key_len + stride - 1) / stride;
    for (uint32_t count = 1; count <= stride; count++) {
        for (int i = 0; i < 4; i++)
            count_salt[salt_len + i] = (uint8_t)(count >> (24 - i * 8));
        crypto_sha512(sha_salt, count_salt, salt_len + 4);
        for (unsigned round = 0; round < rounds; round++) {
            if (progress && progress(context))
                goto out;
            if (round)
                crypto_sha512(sha_salt, tmp, sizeof tmp);
            bcrypt_hash(sha_pass, sha_salt, tmp);
            for (size_t j = 0; j < sizeof out; j++)
                out[j] = round ? out[j] ^ tmp[j] : tmp[j];
        }
        for (size_t i = 0; i < amt; i++) {
            size_t dest = i * stride + count - 1;
            if (dest < key_len)
                key[dest] = out[i];
        }
    }
    result = 0;
out:
    crypto_wipe(sha_pass, sizeof sha_pass);
    crypto_wipe(sha_salt, sizeof sha_salt);
    crypto_wipe(out, sizeof out);
    crypto_wipe(tmp, sizeof tmp);
    crypto_wipe(count_salt, salt_len + 4);
    free(count_salt);
    if (result)
        crypto_wipe(key, key_len);
    return result;
}
