/* SPDX-License-Identifier: MIT */
#include "ddev_boot.h"
#include "ddev_nds.h"
#include <arpa/inet.h>
#include <dswifi9.h>
#include <errno.h>
#include <fcntl.h>
#include <nds.h>
#include <nds/system_counter.h>
#include <netinet/in.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

/* One nonblocking socket; no worker/thread dependency. Never use F_SETFD/CLOEXEC. */
static struct {
    Ddev core;
    uint8_t key[32], nonce[16], tx[DDEV_MAX + 1100], rx[DDEV_MAX + 1100];
    uint8_t reply[DDEV_CHUNK];
    size_t tx_n, sent, received, reply_n;
    uint32_t sequence_hi, sequence_lo, reply_id, reply_code;
    uint32_t last_io, next_poll, clock, backoff, last_job;
    int socket, phase, enabled, nonce_ready, busy;
    struct sockaddr_in server;
    char app[65], revision[65], running_path[DDEV_PATH];
    const char *startup_stage;
    int reported_ready;
    uint32_t failure_since;
    int failing;
} net;

static void disconnect(int failed) {
    if (failed && !net.failing) {
        net.failure_since = net.clock;
        net.failing = 1;
    }
    if (net.socket >= 0)
        close(net.socket);
    net.socket = -1;
    net.phase = 0;
    net.sent = net.received = 0;
    net.next_poll = net.clock + (failed ? net.backoff : 0);
    if (failed && net.backoff < 30000)
        net.backoff = net.backoff * 2 > 30000 ? 30000 : net.backoff * 2;
}
static int hex(unsigned char c) {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    return -1;
}
int ddev_nds_init(const char *application, const char *revision, const DdevHooks *hooks) {
    memset(&net, 0, sizeof net);
    net.socket = -1;
    net.backoff = 1000;
    net.startup_stage = "application identity";
    if (strlen(application) > 64 || strlen(revision) > 64)
        return EINVAL;
    char address[64], port[16], key[80];
    net.startup_stage = "open sd:/DSiDev/agent.cfg";
    FILE *f = fopen("sd:/DSiDev/agent.cfg", "r");
    if (!f)
        return errno ? errno : EIO;
    net.startup_stage = "read pairing config";
    int good = fgets(address, sizeof address, f) && fgets(port, sizeof port, f) &&
               fgets(key, sizeof key, f);
    fclose(f);
    if (!good)
        return EINVAL;
    address[strcspn(address, "\r\n")] = 0;
    key[strcspn(key, "\r\n")] = 0;
    net.startup_stage = "parse host address/port/key";
    char *end;
    unsigned long number = strtoul(port, &end, 10);
    if (!number || number > 65535 || (*end != '\n' && *end != '\r' && *end))
        return EINVAL;
    if (strlen(key) != 64)
        return EINVAL;
    for (int i = 0; i < 32; i++) {
        int a = hex(key[2 * i]), b = hex(key[2 * i + 1]);
        if (a < 0 || b < 0)
            return EINVAL;
        net.key[i] = (a << 4) | b;
    }
    memset(key, 0, sizeof key);
    net.server.sin_family = AF_INET;
    net.server.sin_port = htons((uint16_t)number);
    if (inet_pton(AF_INET, address, &net.server.sin_addr) != 1)
        return EINVAL;
    net.startup_stage = "prepare sd:/DSiDev/work";
    int rc = ddev_init(&net.core, "sd:/DSiDev/work", hooks);
    if (rc)
        return rc;
    strcpy(net.app, application);
    strcpy(net.revision, revision);
    if (__system_argv->argvMagic == ARGV_MAGIC && __system_argv->argc > 0 && __system_argv->argv &&
        __system_argv->argv[0] && !strncmp(__system_argv->argv[0], "sd:/DSiDev/work/", 15) &&
        strlen(__system_argv->argv[0]) < sizeof net.running_path)
        strcpy(net.running_path, __system_argv->argv[0]);
    if (!strcmp(application, "launcher"))
        (void)ddev_boot_recover(net.core.launch_path, sizeof net.core.launch_path);
    net.startup_stage = "write session counter";
    rc = ddev_boot_nonce(net.key, net.nonce);
    if (rc)
        return rc;
    net.nonce_ready = 1;
#ifdef __NDS__
    if (!(TIMER_CR(LIBNDS_TIMER_SYSTEM_COUNTER) & TIMER_ENABLE))
        systemCounterSetup();
#endif
    net.sequence_lo = 1;
    net.enabled = 1;
    net.startup_stage = "ready";
    return 0;
}
const char *ddev_nds_startup_stage(void) {
    return net.startup_stage ? net.startup_stage : "not initialized";
}
int ddev_nds_enabled(void) { return net.enabled; }
int ddev_nds_testing(void) { return net.enabled && net.core.testing; }
void ddev_nds_stop(void) {
    net.enabled = 0;
    disconnect(0);
    ddev_close(&net.core);
    memset(net.key, 0, 32);
}
void ddev_nds_input(unsigned *held, unsigned *pressed, unsigned *x, unsigned *y) {
    if (net.enabled)
        ddev_input_frame(&net.core, held, pressed, x, y);
}
static void make_request(void) {
    uint8_t frame[DDEV_CHUNK + 256];
    uint8_t *p = frame + 64;
    *p++ = (uint8_t)strlen(net.app);
    memcpy(p, net.app, strlen(net.app));
    p += strlen(net.app);
    *p++ = (uint8_t)strlen(net.revision);
    memcpy(p, net.revision, strlen(net.revision));
    p += strlen(net.revision);
    ddev_put32(p, net.reply_id);
    ddev_put32(p + 4, net.reply_code);
    p += 8;
    memcpy(p, net.reply, net.reply_n);
    p += net.reply_n;
    size_t length = (size_t)(p - frame) - 64;
    memcpy(frame, "DDV1", 4);
    memcpy(frame + 4, net.nonce, 16);
    ddev_put32(frame + 20, net.sequence_hi);
    ddev_put32(frame + 24, net.sequence_lo);
    ddev_put32(frame + 28, (uint32_t)length);
    ddev_hmac(net.key, "request", frame, 32, frame + 64, length, frame + 32);
    int header =
        snprintf((char *)net.tx, sizeof net.tx,
                 "POST /v1/exchange HTTP/1.0\r\nHost: dsidev\r\nContent-Length: %u\r\n\r\n",
                 (unsigned)(64 + length));
    memcpy(net.tx + header, frame, 64 + length);
    net.tx_n = header + 64 + length;
}
static int receive_frame(void) {
    /* Header bound and explicit length prevent an untrusted HTTP peer from filling RAM. */
    uint8_t *split = NULL;
    for (size_t i = 3; i < net.received && i < 1024; i++)
        if (!memcmp(net.rx + i - 3, "\r\n\r\n", 4)) {
            split = net.rx + i + 1;
            break;
        }
    if (!split)
        return net.received >= 1024 ? -1 : 0;
    size_t header = (size_t)(split - net.rx);
    if (header < 12 || memcmp(net.rx, "HTTP/1.", 7) || memcmp(net.rx + 8, " 200", 4))
        return -1;
    if (net.received < header + 64)
        return 0;
    size_t length = ddev_u32(split + 28);
    if (length < 4 || length > DDEV_MAX || memcmp(split, "DDV1", 4) ||
        memcmp(split + 4, net.nonce, 16) || ddev_u32(split + 20) != net.sequence_hi ||
        ddev_u32(split + 24) != net.sequence_lo)
        return -1;
    if (net.received < header + 64 + length)
        return 0;
    if (net.received != header + 64 + length)
        return -1;
    uint8_t signature[32];
    ddev_hmac(net.key, "response", split, 32, split + 64, length, signature);
    if (!ddev_equal(signature, split + 32, 32))
        return -1;
    if (++net.sequence_lo == 0)
        net.sequence_hi++;
    if (!net.reported_ready) {
        if (net.running_path[0])
            (void)ddev_boot_ready(net.running_path);
        net.reported_ready = 1;
    }
    uint32_t id = ddev_u32(split + 64);
    net.reply_n = 0;
    net.reply_id = id;
    net.reply_code = 0;
    /* The preceding result is now durably acknowledged by the host. */
    if (net.core.launch_path[0]) {
        char path[DDEV_PATH];
        strcpy(path, net.core.launch_path);
        net.core.launch_path[0] = 0;
        disconnect(0);
        int rc = net.core.hooks.launch(path);
        net.reply_code = rc ? rc : EIO; /* Successful loader never returns. */
        return 1;
    }
    if (id) {
        net.reply_code = ddev_execute(&net.core, split + 68, length - 4, net.reply, &net.reply_n);
        net.last_job = net.clock;
    }
    return 1;
}
void ddev_nds_tick(void) {
    if (!net.enabled || net.busy)
        return;
    net.busy = 1;
    net.clock = (uint32_t)(systemCounterGetTicks() * 1000 / (BUS_CLOCK / 64));
    (void)Wifi_AssocStatus();
    /* The SDK's DONE state can retain an IPv4 address after radio loss. */
    if (net.failing && net.clock - net.failure_since >= 30000) {
        disconnect(0);
        Wifi_DisconnectAP();
        Wifi_AutoConnect();
        net.failure_since = net.clock;
        net.next_poll = net.clock + 1000;
    }
    if (!Wifi_GetIP()) {
        if (net.phase)
            disconnect(1);
        if ((int32_t)(net.clock - net.next_poll) >= 0) {
            Wifi_AutoConnect();
            net.next_poll = net.clock + 10000;
        }
        (void)Wifi_AssocStatus();
        goto done;
    }

    if (net.phase && net.clock - net.last_io > 10000) {
        disconnect(1);
        goto done;
    }
    if (!net.phase) {
        if ((int32_t)(net.clock - net.next_poll) < 0)
            goto done;
        if (!net.tx_n)
            make_request();
        net.socket = socket(AF_INET, SOCK_STREAM, 0);
        if (net.socket < 0) {
            disconnect(1);
            goto done;
        }
        int flags = fcntl(net.socket, F_GETFL, 0);
        if (flags < 0 || fcntl(net.socket, F_SETFL, flags | O_NONBLOCK) < 0) {
            disconnect(1);
            goto done;
        }
        int rc = connect(net.socket, (struct sockaddr *)&net.server, sizeof net.server);
        if (rc < 0 && errno != EINPROGRESS && errno != EWOULDBLOCK) {
            disconnect(1);
            goto done;
        }
        net.phase = 1;
        net.last_io = net.clock;
    }
    if (net.phase == 1) {
        fd_set writefds;
        FD_ZERO(&writefds);
        FD_SET(net.socket, &writefds);
        struct timeval timeout = {0, 0};
        int rc = select(net.socket + 1, NULL, &writefds, NULL, &timeout);
        if (rc < 0) {
            disconnect(1);
            goto done;
        }
        if (!rc)
            goto done;
        int error = 0;
        socklen_t size = sizeof error;
        if (getsockopt(net.socket, SOL_SOCKET, SO_ERROR, &error, &size) || error) {
            disconnect(1);
            goto done;
        }
        net.phase = 2;
    }
    if (net.phase == 2) {
        size_t count = net.tx_n - net.sent;
        if (count > 4096)
            count = 4096;
        int n = send(net.socket, net.tx + net.sent, count, 0);
        if (n < 0) {
            if (errno != EWOULDBLOCK && errno != EAGAIN)
                disconnect(1);
            goto done;
        }
        if (!n) {
            disconnect(1);
            goto done;
        }
        net.sent += n;
        net.last_io = net.clock;
        if (net.sent == net.tx_n)
            net.phase = 3;
        goto done;
    }
    if (net.phase == 3) {
        if (net.received == sizeof net.rx) {
            disconnect(1);
            goto done;
        }
        size_t count = sizeof net.rx - net.received;
        if (count > 4096)
            count = 4096;
        int n = recv(net.socket, net.rx + net.received, count, 0);
        if (n < 0) {
            if (errno != EWOULDBLOCK && errno != EAGAIN)
                disconnect(1);
            goto done;
        }
        if (!n) {
            disconnect(1);
            goto done;
        }
        net.received += n;
        net.last_io = net.clock;
        int rc = receive_frame();
        if (rc < 0) {
            disconnect(1);
            goto done;
        }
        if (rc > 0) {
            disconnect(0);
            net.backoff = 1000;
            net.failing = 0;
            net.tx_n = 0;
            net.next_poll =
                net.clock + (net.reply_id || net.clock - net.last_job < 2000 ? 0 : 2000);
        }
    }
done:
    net.busy = 0;
}
