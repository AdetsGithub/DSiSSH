#include "ed25519_key.h"
#include "monocypher-ed25519.h"
#include "monocypher.h"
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
int ed25519_key_load(const char *path, Ed25519Key *key, char *error, size_t size) {
    static const char begin[] = "-----BEGIN OPENSSH PRIVATE KEY-----";
    static const char end[] = "-----END OPENSSH PRIVATE KEY-----";
    int result = -1;
    const char *why = "Invalid OpenSSH Ed25519 key";
    char *pem = calloc(1, 16385);
    uint8_t *decoded = calloc(1, 16384), derived[32], seed[32], secret[64];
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
    if (!eq(cipher, "none") || !eq(kdf, "none")) {
        why = "Encrypted OpenSSH keys require conversion to supported PEM or an unencrypted "
              "Ed25519 copy";
        goto out;
    }
    if (opts.n || count != 1 || str(&b, &pub) || str(&b, &priv) || b.n)
        goto out;
    if (pub.n != 51 || memcmp(pub.p, "\0\0\0\x0bssh-ed25519\0\0\0\x20", 19))
        goto out;
    Bytes p = priv, type, public_key, private_key, comment;
    uint32_t check1, check2;
    if (u32(&p, &check1) || u32(&p, &check2) || check1 != check2 || str(&p, &type) ||
        !eq(type, "ssh-ed25519") || str(&p, &public_key) || public_key.n != 32 ||
        str(&p, &private_key) || private_key.n != 64 || str(&p, &comment) || p.n > 8 || priv.n % 8)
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
    result = 0;
out:
    if (f)
        fclose(f);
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
    if (result < 0 && size)
        snprintf(error, size, "%s", why);
    return result;
}
