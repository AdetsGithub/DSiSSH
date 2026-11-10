#include "ssh_client.h"
#include "storage.h"
#include <errno.h>
#include <libssh2.h>
#include <mbedtls/base64.h>
#include <mbedtls/sha256.h>
#include <mbedtls/version.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>
#ifdef __NDS__
#include <sys/socket.h>
#else
#include <fcntl.h>
#endif

typedef struct {
    const SshHooks *h;
    LIBSSH2_SESSION *s;
    int fd;
    uint32_t deadline;
    char *error;
    size_t size;
} Client;
static int fail(Client *c, const char *text) {
    snprintf(c->error, c->size, "%s", text);
    return -1;
}
static int ssh_fail(Client *c, const char *stage) {
    char *msg = NULL;
    int n = 0;
    int e = libssh2_session_last_error(c->s, &msg, &n, 0);
    snprintf(c->error, c->size, "%s (%d): %.*s", stage, e, n, msg ? msg : "");
    return -1;
}
static void phase(Client *c, const char *s) {
    c->deadline = c->h->milliseconds(c->h->context) + 60000;
    c->h->status(c->h->context, s);
}
static int wait_io(Client *c) {
    if (c->h->tick(c->h->context) < 0)
        return fail(c, "Cancelled");
    if ((int32_t)(c->h->milliseconds(c->h->context) - c->deadline) >= 0)
        return fail(c, "Connection phase timed out");
    return 0;
}
static int nonblock(int fd) {
#ifdef __NDS__
    unsigned long on = 1;
    return ioctl(fd, FIONBIO, &on);
#else
    int flags = fcntl(fd, F_GETFL, 0);
    return flags < 0 ? -1 : fcntl(fd, F_SETFL, flags | O_NONBLOCK);
#endif
}
static int connect_host(Client *c, const SshProfile *p) {
    struct addrinfo hints = {0}, *list = NULL;
    char port[8];
    snprintf(port, sizeof port, "%u", p->port);
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_family = AF_INET;
    phase(c, "Resolving host...");
    if (getaddrinfo(p->host, port, &hints, &list))
        return fail(c, "DNS lookup failed; try a numeric IP");
    phase(c, "Connecting TCP...");
    for (struct addrinfo *a = list; a; a = a->ai_next) {
        c->fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (c->fd < 0)
            continue;
        if (nonblock(c->fd) < 0) {
            close(c->fd);
            c->fd = -1;
            continue;
        }
        int rc = connect(c->fd, a->ai_addr, a->ai_addrlen);
        if (rc == 0) {
            freeaddrinfo(list);
            return 0;
        }
        if (errno == EINPROGRESS || errno == EWOULDBLOCK || errno == EALREADY) {
            for (;;) {
                fd_set w, e;
                FD_ZERO(&w);
                FD_ZERO(&e);
                FD_SET(c->fd, &w);
                FD_SET(c->fd, &e);
                struct timeval tv = {0, 0};
                rc = select(c->fd + 1, NULL, &w, &e, &tv);
                if (rc > 0) {
                    int err = 0;
                    socklen_t len = sizeof err;
                    if (getsockopt(c->fd, SOL_SOCKET, SO_ERROR, &err, &len) == 0 && err == 0) {
                        freeaddrinfo(list);
                        return 0;
                    }
                    break;
                }
                if (rc < 0 && errno != EINTR)
                    break;
                if (wait_io(c) < 0) {
                    freeaddrinfo(list);
                    return -1;
                }
            }
        }
        close(c->fd);
        c->fd = -1;
    }
    freeaddrinfo(list);
    return fail(c, "TCP connection failed; check host, port and firewall");
}
static int key_mask(int type) {
    switch (type) {
    case LIBSSH2_HOSTKEY_TYPE_RSA:
        return LIBSSH2_KNOWNHOST_KEY_SSHRSA;
    case LIBSSH2_HOSTKEY_TYPE_ECDSA_256:
        return LIBSSH2_KNOWNHOST_KEY_ECDSA_256;
    case LIBSSH2_HOSTKEY_TYPE_ECDSA_384:
        return LIBSSH2_KNOWNHOST_KEY_ECDSA_384;
    case LIBSSH2_HOSTKEY_TYPE_ECDSA_521:
        return LIBSSH2_KNOWNHOST_KEY_ECDSA_521;
    case LIBSSH2_HOSTKEY_TYPE_ED25519:
        return LIBSSH2_KNOWNHOST_KEY_ED25519;
    default:
        return 0;
    }
}
static int verify_host(Client *c, const SshProfile *p, const char *path) {
    size_t len;
    int type;
    const char *key = libssh2_session_hostkey(c->s, &len, &type);
    if (!key || !key_mask(type))
        return fail(c, "Unsupported server host key");
    LIBSSH2_KNOWNHOSTS *hosts = libssh2_knownhost_init(c->s);
    if (!hosts)
        return fail(c, "Out of memory");
    if (storage_recover(path)) {
        libssh2_knownhost_free(hosts);
        return fail(c, "Cannot recover known_hosts");
    }
    FILE *f = fopen(path, "r");
    if (f) {
        fclose(f);
        if (libssh2_knownhost_readfile(hosts, path, LIBSSH2_KNOWNHOST_FILE_OPENSSH) < 0) {
            libssh2_knownhost_free(hosts);
            return fail(c, "Cannot read known_hosts");
        }
    } else if (errno != ENOENT) {
        libssh2_knownhost_free(hosts);
        return fail(c, "Cannot access known_hosts");
    }
    int mask = LIBSSH2_KNOWNHOST_TYPE_PLAIN | LIBSSH2_KNOWNHOST_KEYENC_RAW | key_mask(type);
    int result = libssh2_knownhost_checkp(hosts, p->host, (int)p->port, key, len, mask, NULL);
    if (result == LIBSSH2_KNOWNHOST_CHECK_MATCH) {
        libssh2_knownhost_free(hosts);
        return 0;
    }
    if (result != LIBSSH2_KNOWNHOST_CHECK_NOTFOUND) {
        libssh2_knownhost_free(hosts);
        return fail(c, "HOST KEY CHANGED: refusing login. Verify server independently.");
    }
    unsigned char hash[32], encoded[48];
    size_t out = 0;
#if MBEDTLS_VERSION_NUMBER >= 0x03000000
    int rc = mbedtls_sha256((const unsigned char *)key, len, hash, 0);
#else
    int rc = mbedtls_sha256_ret((const unsigned char *)key, len, hash, 0);
#endif
    if (rc || mbedtls_base64_encode(encoded, sizeof encoded, &out, hash, sizeof hash)) {
        libssh2_knownhost_free(hosts);
        return fail(c, "Fingerprint calculation failed");
    }
    while (out && encoded[out - 1] == '=')
        out--;
    encoded[out] = 0;
    char fingerprint[64];
    snprintf(fingerprint, sizeof fingerprint, "SHA256:%s", encoded);
    if (!c->h->trust(c->h->context, p->host, fingerprint)) {
        libssh2_knownhost_free(hosts);
        return fail(c, "Host not trusted");
    }
    char host[SSH_HOST_MAX + 16];
    if (p->port == 22)
        snprintf(host, sizeof host, "%s", p->host);
    else
        snprintf(host, sizeof host, "[%s]:%u", p->host, p->port);
    char tmp[256];
    int too_long = snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp;
    rc = libssh2_knownhost_addc(hosts, host, NULL, key, len, NULL, 0, mask, NULL);
    if (rc || too_long || libssh2_knownhost_writefile(hosts, tmp, LIBSSH2_KNOWNHOST_FILE_OPENSSH) ||
        storage_replace(tmp, path)) {
        libssh2_knownhost_free(hosts);
        return fail(c, "Cannot save host trust to SD; login stopped");
    }
    libssh2_knownhost_free(hosts);
    return 0;
}
#define RETRY(call, stage)                                                                         \
    do {                                                                                           \
        phase(&c, stage);                                                                          \
        while ((rc = (call)) == LIBSSH2_ERROR_EAGAIN) {                                            \
            if (wait_io(&c) < 0)                                                                   \
                goto cleanup;                                                                      \
        }                                                                                          \
        if (rc < 0) {                                                                              \
            ssh_fail(&c, stage);                                                                   \
            goto cleanup;                                                                          \
        }                                                                                          \
    } while (0)
int ssh_run(const SshProfile *p, const char *password, const char *known_hosts, const SshHooks *h,
            const char *command, char *error, size_t error_size) {
    Client c = {.h = h, .fd = -1, .error = error, .size = error_size};
    LIBSSH2_CHANNEL *ch = NULL;
    int rc, result = -1;
    int initialized = 0;
    if (error_size)
        error[0] = 0;
    if (!profile_valid(p))
        return fail(&c, "Invalid host, port or username");
    if (connect_host(&c, p) < 0)
        goto cleanup;
    if (libssh2_init(0)) {
        fail(&c, "SSH initialization failed");
        goto cleanup;
    }
    initialized = 1;
    c.s = libssh2_session_init();
    if (!c.s) {
        fail(&c, "Cannot allocate SSH session");
        goto cleanup;
    }
    libssh2_session_set_blocking(c.s, 0);
    /* Require SHA-2 KEX, CTR ciphers and SHA-2 MACs; no legacy server changes. */
    libssh2_session_method_pref(
        c.s, LIBSSH2_METHOD_KEX,
        "ecdh-sha2-nistp256,ecdh-sha2-nistp384,ecdh-sha2-nistp521,diffie-hellman-group14-sha256");
    libssh2_session_method_pref(
        c.s, LIBSSH2_METHOD_HOSTKEY,
        "ecdsa-sha2-nistp256,ecdsa-sha2-nistp384,ecdsa-sha2-nistp521,rsa-sha2-512,rsa-sha2-256");
    libssh2_session_method_pref(c.s, LIBSSH2_METHOD_CRYPT_CS, "aes128-ctr,aes256-ctr");
    libssh2_session_method_pref(c.s, LIBSSH2_METHOD_CRYPT_SC, "aes128-ctr,aes256-ctr");
    libssh2_session_method_pref(c.s, LIBSSH2_METHOD_MAC_CS, "hmac-sha2-256,hmac-sha2-512");
    libssh2_session_method_pref(c.s, LIBSSH2_METHOD_MAC_SC, "hmac-sha2-256,hmac-sha2-512");
    RETRY(libssh2_session_handshake(c.s, c.fd), "SSH handshake...");
    h->status(h->context, "Checking server identity...");
    if (verify_host(&c, p, known_hosts) < 0)
        goto cleanup;
    if (p->key[0]) {
        char public_path[SSH_KEY_MAX + 5];
        snprintf(public_path, sizeof public_path, "%s.pub", p->key);
        FILE *public_file = fopen(public_path, "r");
        const char *public_key = NULL;
        if (public_file) {
            fclose(public_file);
            public_key = public_path;
        }
        RETRY(libssh2_userauth_publickey_fromfile(c.s, p->user, public_key, p->key, password),
              "Authenticating key...");
    } else {
        RETRY(libssh2_userauth_password(c.s, p->user, password), "Authenticating password...");
    }
    phase(&c, "Opening session...");
    while (!(ch = libssh2_channel_open_session(c.s))) {
        if (libssh2_session_last_errno(c.s) != LIBSSH2_ERROR_EAGAIN) {
            ssh_fail(&c, "Open channel");
            goto cleanup;
        }
        if (wait_io(&c) < 0)
            goto cleanup;
    }
    if (command) {
        RETRY(libssh2_channel_exec(ch, command), "Executing command...");
    } else {
        RETRY(libssh2_channel_request_pty_ex(ch, "vt100", 5, NULL, 0, 32, 24, 256, 192),
              "Requesting terminal...");
        RETRY(libssh2_channel_shell(ch), "Starting shell...");
    }
    h->status(h->context, "Connected. START: disconnect");
    char pending[512];
    size_t pending_len = 0, pending_off = 0;
    for (;;) {
        if (h->tick(h->context) < 0) {
            result = 0;
            break;
        }
        if (!command && pending_off == pending_len) {
            int count = h->input(h->context, pending, sizeof pending);
            if (count < 0) {
                result = 0;
                break;
            }
            pending_len = (size_t)count;
            pending_off = 0;
        }
        if (pending_off < pending_len) {
            ssize_t n = libssh2_channel_write(ch, pending + pending_off, pending_len - pending_off);
            if (n > 0)
                pending_off += (size_t)n;
            else if (n != LIBSSH2_ERROR_EAGAIN && n < 0) {
                ssh_fail(&c, "Write");
                goto cleanup;
            }
        }
        for (int stream = 0; stream < 2; stream++)
            for (int chunk = 0; chunk < 4; chunk++) {
                char buf[1024];
                ssize_t n = libssh2_channel_read_ex(ch, stream, buf, sizeof buf);
                if (n > 0) {
                    h->output(h->context, buf, (size_t)n);
                    if (command)
                        c.deadline = h->milliseconds(h->context) + 60000;
                } else if (n == 0 || n == LIBSSH2_ERROR_EAGAIN)
                    break;
                else {
                    ssh_fail(&c, "Read");
                    goto cleanup;
                }
            }
        if (libssh2_channel_eof(ch)) {
            result = 0;
            break;
        }
        if (command && (int32_t)(h->milliseconds(h->context) - c.deadline) >= 0) {
            fail(&c, "Command timed out");
            goto cleanup;
        }
    }
cleanup:
    /* All operations stay nonblocking; teardown gets a bounded grace period. */
    if (ch) {
        uint32_t until = h->milliseconds(h->context) + 1000;
        while (libssh2_channel_close(ch) == LIBSSH2_ERROR_EAGAIN) {
            if ((int32_t)(h->milliseconds(h->context) - until) >= 0 || h->tick(h->context) < 0)
                break;
        }
        libssh2_channel_free(ch);
    }
    if (c.s) {
        libssh2_session_disconnect(c.s, "DSiSSH closing");
    }
    if (c.fd >= 0)
        close(c.fd);
    if (c.s)
        libssh2_session_free(c.s);
    if (initialized)
        libssh2_exit();
    return result;
}
