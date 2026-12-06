#include "ed25519_key.h"
#include "monocypher-ed25519.h"
#include "monocypher.h"
#include "openssh_bcrypt.h"
#include <mbedtls/aes.h>
#include <mbedtls/base64.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct {
    const uint8_t *p;
    size_t n;
} Bytes;
static int u32(Bytes *b, uint32_t *v) {
    if (b->n < 4)
        return -1;
    *v = ((uint32_t)b->p[0] << 24) | ((uint32_t)b->p[1] << 16) | ((uint32_t)b->p[2] << 8) | b->p[3];
    b->p += 4;
    b->n -= 4;
    return 0;
}
static int str(Bytes *b, Bytes *v) {
    uint32_t n;
    if (u32(b, &n) || n > b->n)
        return -1;
    *v = (Bytes){b->p, n};
    b->p += n;
    b->n -= n;
    return 0;
}
static int eq(Bytes b, const char *s) {
    return b.n == strlen(s) && !memcmp(b.p, s, b.n);
}
void ed25519_key_wipe(Ed25519Key *key) {
    crypto_wipe(key, sizeof *key);
}
static int load(const char *path, const char *passphrase, Ed25519Key *key, uint8_t *inspect_public,
                int (*progress)(void *), void *context, char *error, size_t size) {
    static const char begin[] = "-----BEGIN OPENSSH PRIVATE KEY-----";
    static const char end[] = "-----END OPENSSH PRIVATE KEY-----";
    int result = -1;
    const char *why = "Invalid OpenSSH Ed25519 key";
    char *pem = calloc(1, 16385);
    uint8_t *decoded = calloc(1, 16384), derived[32], seed[32], secret[64];
    uint8_t material[48] = {0}, counter[16] = {0}, stream[16] = {0};
    FILE *f = NULL;
    ed25519_key_wipe(key);
    if (!pem || !decoded) {
        why = "Out of memory reading key";
        goto out;
    }
    f = fopen(path, "rb");
    if (!f) {
        why = "Cannot open identity file";
        goto out;
    }
    size_t n = fread(pem, 1, 16384, f);
    if (ferror(f) || !feof(f)) {
        why = "Identity file too large or unreadable";
        goto out;
    }
    fclose(f);
    f = NULL;
    if (strncmp(pem, begin, sizeof begin - 1)) {
        result = 1;
        goto out;
    }
    char *finish = strstr(pem, end);
    if (!finish)
        goto out;
    char *body = pem + sizeof begin - 1;
    size_t used = 0;
    for (char *p = body; p < finish; p++)
        if (*p != '\r' && *p != '\n' && *p != ' ' && *p != '\t')
            body[used++] = *p;
    if (mbedtls_base64_decode(decoded, 16384, &n, (uint8_t *)body, used) || n < 15 ||
        memcmp(decoded, "openssh-key-v1\0", 15))
        goto out;
    Bytes b = {decoded + 15, n - 15}, cipher, kdf, opts, pub, priv;
    uint32_t count;
    if (str(&b, &cipher) || str(&b, &kdf) || str(&b, &opts) || u32(&b, &count))
        goto out;
    if (count != 1 || str(&b, &pub) || str(&b, &priv) || b.n)
        goto out;
    if (pub.n != 51 || memcmp(pub.p, "\0\0\0\x0bssh-ed25519\0\0\0\x20", 19))
        goto out;
    size_t block_size = 8;
    if (!eq(cipher, "none")) {
        if ((!eq(cipher, "aes256-ctr") && !eq(cipher, "aes256-cbc")) || !eq(kdf, "bcrypt")) {
            why = "Unsupported OpenSSH key cipher (use aes256-ctr with bcrypt)";
            goto out;
        }
        Bytes options = opts, salt;
        uint32_t rounds;
        if (str(&options, &salt) || u32(&options, &rounds) || options.n || !salt.n ||
            salt.n > 1024 || !rounds || rounds > 1024 || priv.n < 16 || priv.n % 16) {
            why = "Invalid OpenSSH bcrypt options (rounds must be 1-1024)";
            goto out;
        }
        if (inspect_public) {
            memcpy(inspect_public, pub.p, 51);
            result = 2;
            goto out;
        }
        why = "Incorrect private-key passphrase or damaged key";
        result = 2;
        if (!passphrase || !passphrase[0])
            goto out;
        result = -1;
        if (openssh_bcrypt_pbkdf(passphrase, salt.p, salt.n, material, sizeof material, rounds,
                                 progress, context)) {
            why = "Private-key decryption cancelled or failed";
            goto out;
        }
        mbedtls_aes_context aes;
        mbedtls_aes_init(&aes);
        memcpy(counter, material + 32, 16);
        int rc;
        if (eq(cipher, "aes256-ctr")) {
            size_t offset = 0;
            rc = mbedtls_aes_setkey_enc(&aes, material, 256);
            if (!rc)
                rc = mbedtls_aes_crypt_ctr(&aes, priv.n, &offset, counter, stream, priv.p,
                                           (uint8_t *)priv.p);
        } else {
            rc = mbedtls_aes_setkey_dec(&aes, material, 256);
            if (!rc)
                rc = mbedtls_aes_crypt_cbc(&aes, MBEDTLS_AES_DECRYPT, priv.n, counter, priv.p,
                                           (uint8_t *)priv.p);
        }
        mbedtls_aes_free(&aes);
        if (rc)
            goto out;
        block_size = 16;
        result = 2;
    } else if (!eq(kdf, "none") || opts.n) {
        goto out;
    }
    Bytes p = priv, type, public_key, private_key, comment;
    uint32_t check1, check2;
    if (u32(&p, &check1) || u32(&p, &check2) || check1 != check2 || str(&p, &type) ||
        !eq(type, "ssh-ed25519") || str(&p, &public_key) || public_key.n != 32 ||
        str(&p, &private_key) || private_key.n != 64 || str(&p, &comment) || p.n > block_size ||
        priv.n % block_size)
        goto out;
    for (size_t i = 0; i < p.n; i++)
        if (p.p[i] != i + 1)
            goto out;
    memcpy(seed, private_key.p, 32);
    crypto_ed25519_key_pair(secret, derived, seed);
    if (crypto_verify32(derived, public_key.p) || crypto_verify32(derived, private_key.p + 32) ||
        crypto_verify32(derived, pub.p + 19))
        goto out;
    memcpy(key->secret, secret, 64);
    memcpy(key->public_blob, pub.p, 51);
    if (inspect_public)
        memcpy(inspect_public, pub.p, 51);
    result = 0;
out:
    if (f)
        fclose(f);
    crypto_wipe(material, sizeof material);
    crypto_wipe(counter, sizeof counter);
    crypto_wipe(stream, sizeof stream);
    crypto_wipe(seed, sizeof seed);
    crypto_wipe(secret, sizeof secret);
    crypto_wipe(derived, sizeof derived);
    if (pem) {
        crypto_wipe(pem, 16385);
        free(pem);
    }
    if (decoded) {
        crypto_wipe(decoded, 16384);
        free(decoded);
    }
    if ((result < 0 || result == 2) && size)
        snprintf(error, size, "%s", why);
    return result;
}

int ed25519_key_load(const char *path, Ed25519Key *key, char *error, size_t size) {
    return load(path, NULL, key, NULL, NULL, NULL, error, size);
}
int ed25519_key_unlock(const char *path, const char *passphrase, Ed25519Key *key,
                       int (*progress)(void *), void *context, char *error, size_t size) {
    return load(path, passphrase, key, NULL, progress, context, error, size);
}
int ed25519_key_inspect(const char *path, uint8_t public_blob[51], char *error, size_t size) {
    Ed25519Key key;
    memset(public_blob, 0, 51);
    int rc = load(path, NULL, &key, public_blob, NULL, NULL, error, size);
    ed25519_key_wipe(&key);
    return rc;
}
