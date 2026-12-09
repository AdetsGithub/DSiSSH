#include "ssh_client.h"
#include "ed25519_key.h"
#include "monocypher-ed25519.h"
#include "monocypher.h"
#include "ssh_config.h"
#include "storage.h"
#include <arpa/inet.h>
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

#define SSH_RECONNECT_COOLDOWN_MS 15000

typedef struct {
    const SshHooks *h;
    LIBSSH2_SESSION *s;
    LIBSSH2_CHANNEL *tunnel;
    int fd;
    uint32_t deadline;
    char *error;
    size_t size;
    const SshEndpoint *endpoint;
    int credential_cancelled;
    int disconnected;
    int greeting_closed;
    int recv_errno, recv_eof;
    char disconnect_message[128];
} Client;
static void trace(Client *c, const char *message) {
    if (c->h->trace)
        c->h->trace(c->h->context, message);
}
static void trace_result(Client *c, const char *label, int result) {
    char message[112];
    snprintf(message, sizeof message, "%s: %d", label, result);
    trace(c, message);
}
static LIBSSH2_RECV_FUNC(socket_recv) {
    Client *c = *abstract;
    ssize_t n = recv(socket, buffer, length, flags);
    int err = n < 0 ? errno : 0;
    /* Match the pinned libssh2 default receive callback's retry behavior. */
    if (err == EINTR || err == ENOENT || err == EWOULDBLOCK || err == EAGAIN)
        return -EAGAIN;
    c->recv_errno = err;
    c->recv_eof = n == 0;
    return n < 0 ? -err : n;
}
static LIBSSH2_SEND_FUNC(tunnel_send) {
    (void)socket;
    (void)flags;
    Client *c = *abstract;
    ssize_t n = libssh2_channel_write(c->tunnel, buffer, length);
    return n == LIBSSH2_ERROR_EAGAIN ? -EAGAIN : n < 0 ? -EIO : n;
}
static LIBSSH2_RECV_FUNC(tunnel_recv) {
    (void)socket;
    (void)flags;
    Client *c = *abstract;
    ssize_t n = libssh2_channel_read(c->tunnel, buffer, length);
    if (n == LIBSSH2_ERROR_EAGAIN || (n == 0 && !libssh2_channel_eof(c->tunnel)))
        return -EAGAIN;
    return n < 0 ? -EIO : n;
}
static LIBSSH2_USERAUTH_PUBLICKEY_SIGN_FUNC(ed_sign) {
    (void)session;
    Ed25519Key *key = *abstract;
    *sig = malloc(64);
    if (!*sig)
        return -1;
    crypto_ed25519_sign(*sig, key->secret, data, data_len);
    *sig_len = 64;
    return 0;
}
static int fail(Client *c, const char *text) {
    snprintf(c->error, c->size, "%s", text);
    return -1;
}
static LIBSSH2_DISCONNECT_FUNC(server_disconnect) {
    (void)session;
    (void)reason;
    (void)language;
    (void)language_len;
    Client *c = *abstract;
    c->disconnected = 1;
    size_t length = message && message_len > 0 ? (size_t)message_len : 0;
    if (length >= sizeof c->disconnect_message)
        length = sizeof c->disconnect_message - 1;
    for (size_t i = 0; i < length; i++) {
        unsigned char ch = (unsigned char)message[i];
        c->disconnect_message[i] = ch >= 32 && ch < 127 ? (char)ch : ' ';
    }
    c->disconnect_message[length] = 0;
}
static int transport_lost(int error) {
    return error == LIBSSH2_ERROR_SOCKET_RECV || error == LIBSSH2_ERROR_SOCKET_SEND ||
           error == LIBSSH2_ERROR_SOCKET_DISCONNECT;
}
static int ssh_fail(Client *c, const char *stage) {
    char *msg = NULL;
    int n = 0;
    int e = libssh2_session_last_error(c->s, &msg, &n, 0);
    trace_result(c, stage, e);
    if (transport_lost(e) && !c->tunnel) {
        if (c->recv_eof)
            trace(c, "TCP receive reached EOF");
        else if (c->recv_errno)
            trace_result(c, "TCP receive errno", c->recv_errno);
    }
    const char *host =
        c->endpoint ? (c->endpoint->alias[0] ? c->endpoint->alias : c->endpoint->profile.host)
                    : "SSH";
    if (c->disconnected)
        snprintf(c->error, c->size, "%s: %s: server disconnected. %s", host, stage,
                 c->disconnect_message);
    else if (transport_lost(e))
        snprintf(c->error, c->size, "%s: %s (%d): connection lost while waiting for server", host,
                 stage, e);
    else if (e == LIBSSH2_ERROR_TIMEOUT || e == LIBSSH2_ERROR_SOCKET_TIMEOUT)
        snprintf(c->error, c->size, "%s: %s timed out (%d)", host, stage, e);
    else
        snprintf(c->error, c->size, "%s: %s (%d): %.*s", host, stage, e, n, msg ? msg : "");
    return -1;
}
static void phase(Client *c, const char *s) {
    c->deadline = c->h->milliseconds(c->h->context) + 60000;
    trace(c, s);
    c->h->status(c->h->context, s);
}
static int wait_io(Client *c) {
    if (c->h->tick(c->h->context) < 0)
        return fail(c, "Cancelled");
    if ((int32_t)(c->h->milliseconds(c->h->context) - c->deadline) >= 0)
        return fail(c, "Connection phase timed out");
    return 0;
}
static const char *auth_host(Client *c) {
    return c->endpoint->alias[0] ? c->endpoint->alias : c->endpoint->profile.host;
}
static int ask_credential(Client *c, const char *question, int echo, char *response, size_t size) {
    if (!c->h->credential ||
        !c->h->credential(c->h->context, auth_host(c), c->endpoint->profile.user, question, echo,
                          response, size)) {
        c->credential_cancelled = 1;
        return fail(c, "Authentication cancelled");
    }
    return 0;
}
static void trace_methods(Client *c, const char *methods) {
    char message[112];
    snprintf(message, sizeof message, "Server methods:%s%s%s",
             strstr(methods, "publickey") ? " publickey" : "",
             strstr(methods, "keyboard-interactive") ? " keyboard-interactive" : "",
             strstr(methods, "password") ? " password" : "");
    trace(c, message);
}
static int auth_methods(Client *c, const char **methods) {
    const char *user = c->endpoint->profile.user;
    while (!(*methods = libssh2_userauth_list(c->s, user, (unsigned)strlen(user)))) {
        if (libssh2_userauth_authenticated(c->s))
            return 0;
        if (libssh2_session_last_errno(c->s) != LIBSSH2_ERROR_EAGAIN)
            return ssh_fail(c, "Authentication methods");
        if (wait_io(c) < 0)
            return -1;
    }
    trace_methods(c, *methods);
    return 0;
}
static int authenticate_ed25519(Client *c, Ed25519Key *key) {
    void *abstract = key;
    int rc;
    do {
        rc = libssh2_userauth_publickey(c->s, c->endpoint->profile.user, key->public_blob,
                                        sizeof key->public_blob, ed_sign, &abstract);
        if (rc == LIBSSH2_ERROR_EAGAIN && wait_io(c) < 0)
            break;
    } while (rc == LIBSSH2_ERROR_EAGAIN);
    return rc;
}
static int key_progress(void *context) {
    Client *c = context;
    if (c->h->tick(c->h->context) < 0) {
        c->credential_cancelled = 1;
        fail(c, "Private-key decryption cancelled");
        return 1;
    }
    return 0;
}
static int unlock_identity(Client *c, const char *path, const char *initial, Ed25519Key *key,
                           int *prompted, char *error, size_t size) {
    phase(c, "Decrypting private key...");
    int format = ed25519_key_unlock(path, initial, key, key_progress, c, error, size);
    for (int attempt = 0; format == 2 && c->h->credential && attempt < 3; attempt++) {
        *prompted = 1;
        char question[SSH_KEY_MAX + 96], passphrase[256] = {0};
        const char *name = strrchr(path, '/');
        snprintf(question, sizeof question, "%sPrivate-key passphrase:\r\n%s",
                 attempt || (initial && initial[0]) ? "Incorrect passphrase.\r\n" : "",
                 name ? name + 1 : path);
        trace(c, "Requesting private-key passphrase");
        if (ask_credential(c, question, 0, passphrase, sizeof passphrase) < 0) {
            crypto_wipe(passphrase, sizeof passphrase);
            return -1;
        }
        phase(c, "Decrypting private key...");
        format = ed25519_key_unlock(path, passphrase, key, key_progress, c, error, size);
        crypto_wipe(passphrase, sizeof passphrase);
    }
    /* Deriving a key is local work, not network waiting time. */
    phase(c, "Authenticating key...");
    return format;
}
static LIBSSH2_USERAUTH_KBDINT_RESPONSE_FUNC(keyboard_auth) {
    (void)name;
    (void)name_len;
    (void)instruction;
    (void)instruction_len;
    Client *c = *abstract;
    if (num_prompts < 0 || num_prompts > 8) {
        c->credential_cancelled = 1;
        return;
    }
    for (int i = 0; i < num_prompts; i++) {
        char question[192], response[256] = {0};
        snprintf(question, sizeof question, "%.*s",
                 (int)(prompts[i].length > 180 ? 180 : prompts[i].length), prompts[i].text);
        trace(c, "Requesting keyboard-interactive response");
        if (c->credential_cancelled ||
            ask_credential(c, question, prompts[i].echo, response, sizeof response)) {
            crypto_wipe(response, sizeof response);
            continue;
        }
        responses[i].length = (unsigned int)strlen(response);
        responses[i].text = malloc(responses[i].length + 1);
        if (responses[i].text)
            memcpy(responses[i].text, response, responses[i].length + 1);
        else
            c->credential_cancelled = 1;
        crypto_wipe(response, sizeof response);
    }
    phase(c, "Sending challenge responses...");
}
static int open_hop(Client *c, Client *root, Client *parent, const char *known_hosts);
static void close_hop(Client *node, Client *root);
static int reconnect_hop(Client *c, Client *root, Client *parent, const char *known_hosts) {
    close_hop(c, root);
    if (open_hop(c, root, parent, known_hosts) == 0)
        return 0;
    if (!c->greeting_closed)
        return -1;

    close_hop(c, root);
    phase(c, "Gateway closed before SSH.\nRetrying in 15 seconds...");
    uint32_t retry_at = c->h->milliseconds(c->h->context) + SSH_RECONNECT_COOLDOWN_MS;
    while ((int32_t)(c->h->milliseconds(c->h->context) - retry_at) < 0)
        if (wait_io(c) < 0)
            return -1;
    return open_hop(c, root, parent, known_hosts);
}
static int socket_closed(Client *c) {
    char byte;
    ssize_t n = recv(c->fd, &byte, sizeof byte, MSG_PEEK);
    return n == 0 || (n < 0 && (errno == ECONNRESET || errno == ECONNABORTED || errno == ENOTCONN ||
                                errno == ETIMEDOUT));
}
static int reopen_for_password(Client *c, const char *known_hosts, Ed25519Key *key) {
    phase(c, "Reconnecting before password...");
    if (reconnect_hop(c, c, NULL, known_hosts) < 0)
        return -1;
    if (key) {
        phase(c, "Authenticating key...");
        int rc = authenticate_ed25519(c, key);
        if (rc == LIBSSH2_ERROR_EAGAIN)
            return -1;
        if (c->disconnected || (rc && rc != LIBSSH2_ERROR_AUTHENTICATION_FAILED &&
                                rc != LIBSSH2_ERROR_PUBLICKEY_UNVERIFIED))
            return ssh_fail(c, "Key authentication");
    }
    if (libssh2_userauth_authenticated(c->s))
        return 0;
    const char *methods;
    phase(c, "Checking password authentication...");
    if (auth_methods(c, &methods) < 0)
        return -1;
    if (methods && !strstr(methods, "password"))
        return fail(c, "Server no longer offers plain password authentication");
    return 0;
}
static int password_fallback(Client *c, const char *methods, const char *reconnect_hosts,
                             Ed25519Key *key, int password_after_key) {
    const SshProfile *p = &c->endpoint->profile;
    if (!c->h->credential)
        return ssh_fail(c, "No configured identity accepted");
    phase(c, "Checking password authentication...");
    if (!methods && auth_methods(c, &methods) < 0)
        return -1;
    if (libssh2_userauth_authenticated(c->s))
        return 0;
    /* Copy flags before another libssh2 call can invalidate the list. */
    int password_allowed = strstr(methods, "password") != NULL;
    int keyboard_allowed = strstr(methods, "keyboard-interactive") != NULL;
    if (!password_allowed && !keyboard_allowed)
        return fail(c, "Server offers no password authentication");
    int keyboard_tried = 0;
    for (int attempt = 0; attempt < 3; attempt++) {
        int rc;
        const char *stage;
        /* Prefer the server's challenge flow (PAM/MFA), like OpenSSH. A
         * rejected challenge may still fall back to the plain password method. */
        if (keyboard_allowed && (!keyboard_tried || !password_allowed)) {
            keyboard_tried = 1;
            stage = "Keyboard-interactive authentication";
            phase(c, "Authenticating password challenge...");
            do {
                rc = libssh2_userauth_keyboard_interactive(c->s, p->user, keyboard_auth);
                if (c->credential_cancelled)
                    return fail(c, "Authentication cancelled");
                if (rc == LIBSSH2_ERROR_EAGAIN && wait_io(c) < 0)
                    return -1;
            } while (rc == LIBSSH2_ERROR_EAGAIN);
        } else {
            stage = "Password authentication";
            /* Give a key-plus-password login a fresh grace period after typing.
             * Close the first session while it can still disconnect cleanly. */
            if (reconnect_hosts && password_after_key) {
                trace(c, "Closing SSH before account password prompt");
                close_hop(c, c);
            }
            trace(c, "Requesting account password");
            char response[256] = {0};
            const char *question = attempt ? "Password rejected. Try again:" : "Password:";
            if (ask_credential(c, question, 0, response, sizeof response) < 0) {
                crypto_wipe(response, sizeof response);
                return -1;
            }
            /* An expired login can leave a TCP FIN queued while the prompt is open. */
            if (reconnect_hosts && (c->fd < 0 || socket_closed(c))) {
                int reopened = reopen_for_password(c, reconnect_hosts, key);
                if (reopened < 0 || libssh2_userauth_authenticated(c->s)) {
                    crypto_wipe(response, sizeof response);
                    return reopened;
                }
            }
            reconnect_hosts = NULL;
            phase(c, "Authenticating password...");
            do {
                rc = libssh2_userauth_password(c->s, p->user, response);
                if (rc == LIBSSH2_ERROR_EAGAIN && wait_io(c) < 0) {
                    crypto_wipe(response, sizeof response);
                    return -1;
                }
            } while (rc == LIBSSH2_ERROR_EAGAIN);
            crypto_wipe(response, sizeof response);
        }
        if (!rc)
            return 0;
        if (c->disconnected || rc != LIBSSH2_ERROR_AUTHENTICATION_FAILED)
            return ssh_fail(c, stage);
    }
    return fail(c, "Password rejected after 3 attempts");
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
        if (c->h->trace) {
            char ip[INET_ADDRSTRLEN], message[64];
            const struct sockaddr_in *address = (const struct sockaddr_in *)a->ai_addr;
            if (inet_ntop(AF_INET, &address->sin_addr, ip, sizeof ip)) {
                snprintf(message, sizeof message, "TCP endpoint %s:%u", ip, p->port);
                trace(c, message);
            }
        }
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
int ssh_probe_tcp(void *context, const char *host, unsigned port, unsigned timeout) {
    const SshHooks *h = context;
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(port)};
    if (inet_aton(host, &a.sin_addr) == 0)
        return 0;
    int fd = socket(AF_INET, SOCK_STREAM, 0), ok = 0;
    if (fd < 0)
        return 0;
    if (nonblock(fd) < 0) {
        close(fd);
        return 0;
    }
    int rc = connect(fd, (struct sockaddr *)&a, sizeof a);
    if (!rc)
        ok = 1;
    else if (errno == EINPROGRESS || errno == EWOULDBLOCK || errno == EALREADY) {
        uint32_t start = h->milliseconds(h->context);
        while (h->milliseconds(h->context) - start < timeout) {
            fd_set w;
            FD_ZERO(&w);
            FD_SET(fd, &w);
            struct timeval tv = {0, 0};
            if (select(fd + 1, NULL, &w, NULL, &tv) > 0) {
                int err = 0;
                socklen_t len = sizeof err;
                ok = !getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) && !err;
                break;
            }
            if (h->tick(h->context) < 0)
                break;
        }
    }
    close(fd);
    return ok;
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
static int open_hop(Client *c, Client *root, Client *parent, const char *known_hosts) {
    const SshProfile *p = &c->endpoint->profile;
    const SshHooks *h = c->h;
    c->greeting_closed = 0;
    if (parent) {
        if (root->fd < 0)
            return fail(c, "ProxyJump connection closed");
        char stage[SSH_HOST_MAX + 32];
        snprintf(stage, sizeof stage, "ProxyJump to %s:%u", p->host, p->port);
        phase(c, "Opening ProxyJump tunnel...");
        trace(c, stage);
        while (!(c->tunnel = libssh2_channel_direct_tcpip(parent->s, p->host, (int)p->port))) {
            if (libssh2_session_last_errno(parent->s) != LIBSSH2_ERROR_EAGAIN)
                return ssh_fail(parent, stage);
            if (wait_io(c) < 0)
                return -1;
        }
    } else if (connect_host(c, p) < 0) {
        return -1;
    }
    c->s = libssh2_session_init_ex(NULL, NULL, NULL, c);
    if (!c->s)
        return fail(c, "Cannot allocate SSH session");
    if (c->tunnel) {
        libssh2_session_callback_set2(c->s, LIBSSH2_CALLBACK_SEND,
                                      (libssh2_cb_generic *)tunnel_send);
        libssh2_session_callback_set2(c->s, LIBSSH2_CALLBACK_RECV,
                                      (libssh2_cb_generic *)tunnel_recv);
    } else if (c->h->trace) {
        libssh2_session_callback_set2(c->s, LIBSSH2_CALLBACK_RECV,
                                      (libssh2_cb_generic *)socket_recv);
    }
    libssh2_session_callback_set2(c->s, LIBSSH2_CALLBACK_DISCONNECT,
                                  (libssh2_cb_generic *)server_disconnect);
    libssh2_session_set_blocking(c->s, 0);
    /* Require SHA-2 KEX, CTR ciphers and SHA-2 MACs; no legacy server changes. */
    libssh2_session_method_pref(c->s, LIBSSH2_METHOD_KEX,
                                "ecdh-sha2-nistp256,ecdh-sha2-nistp384,ecdh-sha2-nistp521,"
                                "diffie-hellman-group14-sha256");
    libssh2_session_method_pref(c->s, LIBSSH2_METHOD_HOSTKEY,
                                "ecdsa-sha2-nistp256,ecdsa-sha2-nistp384,ecdsa-sha2-nistp521,"
                                "rsa-sha2-512,rsa-sha2-256");
    libssh2_session_method_pref(c->s, LIBSSH2_METHOD_CRYPT_CS, "aes128-ctr,aes256-ctr");
    libssh2_session_method_pref(c->s, LIBSSH2_METHOD_CRYPT_SC, "aes128-ctr,aes256-ctr");
    libssh2_session_method_pref(c->s, LIBSSH2_METHOD_MAC_CS, "hmac-sha2-256,hmac-sha2-512");
    libssh2_session_method_pref(c->s, LIBSSH2_METHOD_MAC_SC, "hmac-sha2-256,hmac-sha2-512");
    phase(c, "SSH handshake...");
    int rc;
    while ((rc = libssh2_session_handshake(c->s, root->fd)) == LIBSSH2_ERROR_EAGAIN) {
        if (wait_io(c) < 0)
            return -1;
    }
    if (rc < 0) {
        const char *banner = libssh2_session_banner_get(c->s);
        c->greeting_closed =
            !c->disconnected && transport_lost(rc) && (!banner || strncmp(banner, "SSH-", 4));
        return ssh_fail(c, "SSH handshake");
    }
    h->status(h->context, "Checking server identity...");
    return verify_host(c, p, known_hosts);
}
static void close_hop(Client *node, Client *root) {
    const SshHooks *h = node->h;
    if (node->s) {
        libssh2_session_disconnect(node->s, "DSiSSH closing");
        uint32_t until = h->milliseconds(h->context) + 1000;
        while (libssh2_session_free(node->s) == LIBSSH2_ERROR_EAGAIN) {
            if ((int32_t)(h->milliseconds(h->context) - until) >= 0) {
                /* Close the shared transport so libssh2 can discard
                 * pending shutdown packets and free all contexts. */
                if (root->fd >= 0) {
                    close(root->fd);
                    root->fd = -1;
                }
            }
            h->tick(h->context);
        }
        node->s = NULL;
    }
    if (node->tunnel) {
        uint32_t until = h->milliseconds(h->context) + 1000;
        while (libssh2_channel_free(node->tunnel) == LIBSSH2_ERROR_EAGAIN) {
            if ((int32_t)(h->milliseconds(h->context) - until) >= 0 && root->fd >= 0) {
                close(root->fd);
                root->fd = -1;
            }
            h->tick(h->context);
        }
        node->tunnel = NULL;
    }
    if (node == root && root->fd >= 0) {
        close(root->fd);
        root->fd = -1;
    }
}
#define RETRY(call, stage)                                                                         \
    do {                                                                                           \
        phase(c, stage);                                                                           \
        while ((rc = (call)) == LIBSSH2_ERROR_EAGAIN) {                                            \
            if (wait_io(c) < 0)                                                                    \
                goto cleanup;                                                                      \
        }                                                                                          \
        if (rc < 0) {                                                                              \
            ssh_fail(c, stage);                                                                    \
            goto cleanup;                                                                          \
        }                                                                                          \
    } while (0)
int ssh_run_route(const SshRoute *route, const char *password, const char *known_hosts,
                  const SshHooks *h, const char *command, char *error, size_t error_size) {
    if (!route || route->count < 1 || route->count > SSH_ROUTE_HOPS) {
        snprintf(error, error_size, "Invalid SSH route");
        return -1;
    }
    Client *clients = calloc((size_t)route->count, sizeof *clients);
    if (!clients) {
        snprintf(error, error_size, "Out of memory");
        return -1;
    }
    for (int i = 0; i < route->count; i++)
        clients[i] = (Client){.h = h, .fd = -1, .error = error, .size = error_size};
    Client *c = &clients[0];
    const SshProfile *p = &route->endpoint[0].profile;
    LIBSSH2_CHANNEL *ch = NULL;
    int rc, result = -1;
    int initialized = 0;
    if (error_size)
        error[0] = 0;
    for (int i = 0; i < route->count; i++)
        if (!profile_valid(&route->endpoint[i].profile)) {
            fail(c, "Invalid host, port or username");
            goto cleanup;
        }
    if (libssh2_init(0)) {
        fail(c, "SSH initialization failed");
        goto cleanup;
    }
    initialized = 1;
    for (int hop = 0; hop < route->count; hop++) {
        c = &clients[hop];
        c->endpoint = &route->endpoint[hop];
        p = &route->endpoint[hop].profile;
        Client *parent = hop ? &clients[hop - 1] : NULL;
        if (open_hop(c, &clients[0], parent, known_hosts) < 0)
            goto cleanup;
        const SshEndpoint *ep = &route->endpoint[hop];
        if (ep->identity_count || p->key[0]) {
            /* Off-campus gateways may disable keys entirely. Discover that
             * before asking for a passphrase or spending time deriving a key. */
            const char *methods;
            phase(c, "Checking authentication methods...");
            if (auth_methods(c, &methods) < 0)
                goto cleanup;
            if (libssh2_userauth_authenticated(c->s))
                continue;
            int password_was_available = strstr(methods, "password") != NULL;
            if (!strstr(methods, "publickey")) {
                if (password_fallback(c, methods, parent ? NULL : known_hosts, NULL, 0) < 0)
                    goto cleanup;
                continue;
            }
            int authenticated = 0;
            int reconnected = 0;
            int count = ep->identity_count ? ep->identity_count : 1;
            Ed25519Key key;
            int retain_key = 0;
            for (int k = 0; k < count; k++) {
                const char *path = ep->identity_count ? ep->identities[k] : p->key;
                char key_error[160];
                int prompted = 0;
                int format = unlock_identity(c, path, password, &key, &prompted, key_error,
                                             sizeof key_error);
                if (c->credential_cancelled) {
                    ed25519_key_wipe(&key);
                    goto cleanup;
                }
                if (format == 2) {
                    fail(c, key_error);
                    goto cleanup;
                }
                phase(c, "Authenticating key...");
                if (format == 0) {
                    for (;;) {
                        rc = authenticate_ed25519(c, &key);
                        if (rc == LIBSSH2_ERROR_EAGAIN) {
                            ed25519_key_wipe(&key);
                            goto cleanup;
                        }
                        if (!prompted || reconnected || c->disconnected || !transport_lost(rc))
                            break;
                        /* The server's login grace period may have ended during local unlock. */
                        reconnected = 1;
                        h->status(h->context, "Reconnecting after key unlock...");
                        if (reconnect_hop(c, &clients[0], parent, known_hosts) < 0) {
                            ed25519_key_wipe(&key);
                            goto cleanup;
                        }
                        phase(c, "Authenticating key...");
                    }
                    retain_key = !parent && count == 1 && !c->disconnected &&
                                 (rc == LIBSSH2_ERROR_AUTHENTICATION_FAILED ||
                                  rc == LIBSSH2_ERROR_PUBLICKEY_UNVERIFIED);
                    if (!retain_key)
                        ed25519_key_wipe(&key);
                } else if (format == 1) {
                    char public_path[SSH_KEY_MAX + 5];
                    snprintf(public_path, sizeof public_path, "%s.pub", path);
                    FILE *pub = fopen(public_path, "r");
                    const char *public_key = pub ? public_path : NULL;
                    if (pub)
                        fclose(pub);
                    do {
                        rc = libssh2_userauth_publickey_fromfile(c->s, p->user, public_key, path,
                                                                 password);
                        if (rc == LIBSSH2_ERROR_EAGAIN && wait_io(c) < 0)
                            goto cleanup;
                    } while (rc == LIBSSH2_ERROR_EAGAIN);
                } else {
                    if (count == 1 && !h->credential) {
                        fail(c, key_error);
                        goto cleanup;
                    }
                    continue;
                }
                if (!rc) {
                    authenticated = 1;
                    break;
                }
                trace_result(c, "Public-key authentication", rc);
                if (c->disconnected) {
                    ssh_fail(c, "Key authentication");
                    goto cleanup;
                }
                if (rc != LIBSSH2_ERROR_AUTHENTICATION_FAILED &&
                    rc != LIBSSH2_ERROR_PUBLICKEY_UNVERIFIED && rc != LIBSSH2_ERROR_FILE &&
                    rc != LIBSSH2_ERROR_KEYFILE_AUTH_FAILED) {
                    ssh_fail(c, "Key authentication");
                    goto cleanup;
                }
            }
            if (!authenticated) {
                rc = password_fallback(c, NULL, retain_key ? known_hosts : NULL,
                                       retain_key ? &key : NULL, !password_was_available);
                if (retain_key)
                    ed25519_key_wipe(&key);
                if (rc < 0)
                    goto cleanup;
            }
        } else if (!password[0] && h->credential) {
            if (password_fallback(c, NULL, parent ? NULL : known_hosts, NULL, 0) < 0)
                goto cleanup;
        } else {
            RETRY(libssh2_userauth_password(c->s, p->user, password), "Authenticating password...");
        }
    }
    phase(c, "Opening session...");
    while (!(ch = libssh2_channel_open_session(c->s))) {
        if (libssh2_session_last_errno(c->s) != LIBSSH2_ERROR_EAGAIN) {
            ssh_fail(c, "Open channel");
            goto cleanup;
        }
        if (wait_io(c) < 0)
            goto cleanup;
    }
    if (command) {
        RETRY(libssh2_channel_exec(ch, command), "Executing command...");
    } else {
        /* tmux uses the terminal's xterm mouse capability to enable wheel reports. */
        RETRY(libssh2_channel_request_pty_ex(ch, "xterm", 5, NULL, 0, 32, 24, 256, 192),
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
                ssh_fail(c, "Write");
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
                        c->deadline = h->milliseconds(h->context) + 60000;
                } else if (n == 0 || n == LIBSSH2_ERROR_EAGAIN)
                    break;
                else {
                    ssh_fail(c, "Read");
                    goto cleanup;
                }
            }
        if (libssh2_channel_eof(ch)) {
            result = 0;
            break;
        }
        if (command && (int32_t)(h->milliseconds(h->context) - c->deadline) >= 0) {
            fail(c, "Command timed out");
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
    for (int hop = route->count - 1; hop >= 0; hop--)
        close_hop(&clients[hop], &clients[0]);
    free(clients);
    if (initialized)
        libssh2_exit();
    return result;
}
int ssh_run(const SshProfile *p, const char *password, const char *known_hosts, const SshHooks *h,
            const char *command, char *error, size_t error_size) {
    SshRoute *route = calloc(1, sizeof *route);
    if (!route) {
        snprintf(error, error_size, "Out of memory");
        return -1;
    }
    route->count = 1;
    route->endpoint[0].profile = *p;
    int rc = ssh_run_route(route, password, known_hosts, h, command, error, error_size);
    free(route);
    return rc;
}
