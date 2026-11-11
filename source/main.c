#include "ssh_client.h"
#include "terminal.h"
#include <dswifi9.h>
#include <fat.h>
#include <nds.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static Terminal terminal;
static PrintConsole lower;
static Keyboard *keyboard;
static uint8_t glyphs[256][8];
static uint16_t colors[16];
static uint16_t *pixels;
static volatile uint32_t frames;
static char queue[512];
static size_t queued;
static int session_active;
static unsigned keys;
static int typed;
static const char *data_dir = "sd:/DSiSSH";
static char hosts_path[96], profiles_path[96];
static void vblank(void) {
    frames++;
}
static uint32_t millis(void *ctx) {
    (void)ctx;
    return (frames / 60u) * 1000u + (frames % 60u) * 1000u / 60u;
}
static void draw(void) {
    if (!terminal.dirty)
        return;
    for (int y = 0; y < TERM_ROWS; y++) {
        const Cell *row = term_row(&terminal, y);
        for (int x = 0; x < TERM_COLS; x++) {
            const Cell *c = &row[x];
            int fg = c->fg & 15, bg = c->bg & 15;
            int cursor = !terminal.view && terminal.cursor && x == terminal.x && y == terminal.y;
            for (int yy = 0; yy < 8; yy++) {
                uint8_t bits = glyphs[c->ch][yy];
                for (int xx = 0; xx < 8; xx++) {
                    int on = (bits >> (7 - xx)) & 1;
                    if (cursor && yy == 7)
                        on = !on;
                    pixels[(y * 8 + yy) * 256 + x * 8 + xx] = colors[on ? fg : bg];
                }
            }
        }
    }
    terminal.dirty = 0;
}
static void text(const char *s) {
    term_feed(&terminal, s, strlen(s));
}
static void screen(const char *s) {
    term_init(&terminal);
    text(s);
    draw();
}
static void status(void *ctx, const char *s) {
    (void)ctx;
    if (!strncmp(s, "Connected.", 10)) {
        session_active = 1;
        term_init(&terminal);
    }
    consoleSelect(&lower);
    consoleClear();
    printf("DSiSSH\n%.200s\n", s);
    if (session_active)
        printf("Y:Ctrl X:Alt R:Esc\nL+Up/Down: scrollback\nSTART: disconnect\n");
}
static void enqueue(const char *s, size_t n) {
    if (n <= sizeof queue - queued) {
        memcpy(queue + queued, s, n);
        queued += n;
    }
}
static void arrow(char c) {
    char seq[3] = {27, terminal.app_cursor ? 'O' : '[', c};
    enqueue(seq, sizeof seq);
}
static int tick(void *ctx) {
    (void)ctx;
    draw();
    swiWaitForVBlank();
    scanKeys();
    keys = keysDownRepeat();
    typed = keyboardUpdate();
    if (!session_active)
        return (keysDown() & KEY_START) ? -1 : 0;
    if (keysDown() & KEY_START)
        return -1;
    if (keysHeld() & KEY_L) {
        if (keys & KEY_UP)
            term_scroll_view(&terminal, 8);
        if (keys & KEY_DOWN)
            term_scroll_view(&terminal, -8);
        return 0;
    }
    if (keys & KEY_UP)
        arrow('A');
    if (keys & KEY_DOWN)
        arrow('B');
    if (keys & KEY_RIGHT)
        arrow('C');
    if (keys & KEY_LEFT)
        arrow('D');
    if (keys & KEY_R)
        enqueue("\033", 1);
    int c = typed;
    if (c == DVK_UP)
        arrow('A');
    else if (c == DVK_DOWN)
        arrow('B');
    else if (c == DVK_RIGHT)
        arrow('C');
    else if (c == DVK_LEFT)
        arrow('D');
    else if (c > 0 && c < 128) {
        if (c == '\n')
            c = '\r';
        if (c == '\b')
            c = 127;
        if ((keysHeld() & KEY_Y) || keyboard->ctrlPressed) {
            if (c >= 'a' && c <= 'z')
                c -= 32;
            if (c >= '@' && c <= '_')
                c &= 31;
            else if (c == ' ')
                c = 0;
        }
        if ((keysHeld() & KEY_X) || keyboard->altPressed)
            enqueue("\033", 1);
        char ch = (char)c;
        enqueue(&ch, 1);
        terminal.view = 0;
        terminal.dirty = 1;
    }
    return 0;
}
static int input(void *ctx, char *out, size_t max) {
    (void)ctx;
    size_t n = queued < max ? queued : max;
    memcpy(out, queue, n);
    memmove(queue, queue + n, queued - n);
    queued -= n;
    return (int)n;
}
static void output(void *ctx, const char *s, size_t n) {
    (void)ctx;
    term_feed(&terminal, s, n);
    if (terminal.reply_len) {
        enqueue(terminal.reply, terminal.reply_len);
        terminal.reply_len = 0;
    }
}
static int prompt(const char *label, char *value, size_t size, int secret) {
    size_t len = strlen(value);
    status(NULL, "Type using touch keyboard.\nEnter: accept  START: cancel");
    for (;;) {
        term_init(&terminal);
        text(label);
        text("\r\n\r\n");
        if (secret) {
            for (size_t i = 0; i < len; i++)
                text("*");
        } else
            text(value);
        text("_ ");
        draw();
        if (tick(NULL) < 0)
            return 0;
        int c = typed;
        if (c == '\n' || c == '\r')
            return 1;
        if (c == '\b' && len)
            value[--len] = 0;
        else if (c >= 32 && c < 127 && len + 1 < size) {
            value[len++] = (char)c;
            value[len] = 0;
        }
    }
}
static int trust(void *ctx, const char *host, const char *fingerprint) {
    (void)ctx;
    screen("New SSH server\r\n\r\n");
    text(host);
    text("\r\n\r\n");
    text(fingerprint);
    text("\r\n\r\nCompare with your server's\r\nfingerprint before accepting.\r\n\r\nA: trust and "
         "save\r\nB: reject");
    draw();
    status(NULL, "Verify server fingerprint.\nA: accept  B: reject");
    for (;;) {
        if (tick(NULL) < 0)
            return 0;
        if (keysDown() & KEY_A)
            return 1;
        if (keysDown() & KEY_B)
            return 0;
    }
}
static void acknowledge(const char *msg) {
    status(NULL, "A: continue");
    screen(msg);
    while (1) {
        tick(NULL);
        if (keysDown() & KEY_A)
            break;
    }
}
static int choose_profile(SshProfile *list, int count) {
    int sel = 0;
    for (;;) {
        term_init(&terminal);
        text("DSiSSH - choose host\r\n\r\n");
        for (int i = 0; i < count; i++) {
            char line[200];
            snprintf(line, sizeof line, "%c %.10s@%.17s\r\n", sel == i ? '>' : ' ', list[i].user,
                     list[i].host);
            text(line);
        }
        text(sel == count ? "> New connection\r\n" : "  New connection\r\n");
        draw();
        status(NULL, "Up/Down: select\nA: open/edit  START: quit");
        if (tick(NULL) < 0)
            return -1;
        if (keys & KEY_UP)
            sel = (sel + count) % (count + 1);
        if (keys & KEY_DOWN)
            sel = (sel + 1) % (count + 1);
        if (keysDown() & KEY_A)
            return sel;
    }
}
static void init_ui(void) {
    videoSetMode(MODE_0_2D);
    videoSetModeSub(MODE_0_2D);
    vramSetBankA(VRAM_A_MAIN_BG);
    vramSetBankC(VRAM_C_SUB_BG);
    lcdMainOnTop();
    PrintConsole upper;
    consoleInit(&upper, 0, BgType_Text4bpp, BgSize_T_256x256, 31, 0, true, true);
    /* Extract the SDK font once, then render coloured cells into a bitmap. */
    ConsoleFont *f = &upper.font;
    for (unsigned ch = f->asciiOffset; ch < 256 && ch < f->asciiOffset + f->numChars; ch++) {
        unsigned index = ch - f->asciiOffset;
        for (int y = 0; y < 8; y++)
            for (int x = 0; x < 8; x++) {
                const uint8_t *src = f->gfx;
                unsigned bit = 0;
                if (f->bpp == 1)
                    bit = (src[index * 8 + y] >> x) & 1;
                else if (f->bpp == 4)
                    bit = (src[index * 32 + y * 4 + x / 2] >> ((x % 2) * 4)) & 15;
                else if (f->bpp == 8)
                    bit = src[index * 64 + y * 8 + x];
                if (bit)
                    glyphs[ch][y] |= (uint8_t)(1 << (7 - x));
            }
    }
    videoSetMode(MODE_5_2D);
    int bg = bgInit(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
    pixels = bgGetGfxPtr(bg);
    for (int i = 0; i < 16; i++) {
        int v = (i & 8) ? 31 : 21;
        int r = (i & 1) ? v : 0, g = (i & 2) ? v : 0, b = (i & 4) ? v : 0;
        if (i == 8)
            r = g = b = 10;
        colors[i] = RGB15(r, g, b) | BIT(15);
    }
    consoleInit(&lower, 0, BgType_Text4bpp, BgSize_T_256x256, 31, 3, false, true);
    consoleSetWindow(&lower, 0, 0, 32, 7);
    keyboard = keyboardDemoInit();
    keyboard->scrollSpeed = 0;
    keyboardModifierModeSet(KeyboardModifiersStickOnce);
    keyboardShow();
    keysSetRepeat(25, 5);
    irqSet(IRQ_VBLANK, vblank);
    irqEnable(IRQ_VBLANK);
    term_init(&terminal);
}
int main(void) {
    init_ui();
#ifdef DSISSH_PREVIEW
    status(NULL, "Connected. UI preview only");
    screen("DSiSSH terminal preview\r\n\r\n"
           "\033[31mRed \033[32mGreen \033[34mBlue\033[0m\r\n"
           "\033(0lqqqqqqqqqqqqqqqqqqqqqqqqqqk\r\nx\033(B 32 columns / 24 rows    "
           "\033(0x\r\nmqqqqqqqqqqqqqqqqqqqqqqqqqqj\033(B\r\n"
           "\r\nTouch keyboard to type:\r\n$ ");
    while (tick(NULL) >= 0) {
        char buffer[512];
        int n = input(NULL, buffer, sizeof buffer);
        output(NULL, buffer, (size_t)n);
    }
    return 0;
#endif
    screen("DSiSSH\r\n\r\nConnecting to saved Wi-Fi...\r\n");
    status(NULL, "Connecting to firmware profiles...");
    if (!isDSiMode()) {
        acknowledge("DSi mode required.\r\n\r\nIn TWiLight Menu++, select this\r\napplication, "
                    "press Y and choose\r\nDSi mode. Then launch again.\r\n");
        return 1;
    }
    if (!fatInitDefault()) {
        acknowledge("Cannot access SD card.\r\nCheck launcher SD access.\r\n");
        return 1;
    }
    mkdir(data_dir, 0777);
    struct stat st;
    if (stat(data_dir, &st)) {
        data_dir = "fat:/DSiSSH";
        mkdir(data_dir, 0777);
    }
    if (stat(data_dir, &st)) {
        acknowledge("Cannot create DSiSSH directory\r\non SD card.\r\n");
        return 1;
    }
    snprintf(hosts_path, sizeof hosts_path, "%s/known_hosts", data_dir);
    snprintf(profiles_path, sizeof profiles_path, "%s/profiles.tsv", data_dir);
    /* Wi-Fi must initialize before Mbed TLS requests entropy from Wifi_Random. */
    if (!Wifi_InitDefault(WFC_CONNECT | WIFI_ATTEMPT_DSI_MODE)) {
        acknowledge("Wi-Fi connection failed.\r\nConfigure a saved connection\r\nin DSi System "
                    "Settings.\r\n");
        return 1;
    }
    struct in_addr ip = {.s_addr = Wifi_GetIP()};
    char connected[100];
    snprintf(connected, sizeof connected, "Wi-Fi connected: %s", inet_ntoa(ip));
    status(NULL, connected);
    SshProfile profiles[8];
    int count = profiles_load(profiles_path, profiles, 8);
    for (;;) {
        int selected = choose_profile(profiles, count);
        if (selected < 0)
            break;
        SshProfile profile = {.port = 22};
        if (selected < count)
            profile = profiles[selected];
        if (!prompt("Host name or IPv4 address:", profile.host, sizeof profile.host, 0))
            continue;
        char port[8];
        snprintf(port, sizeof port, "%u", profile.port);
        if (!prompt("SSH port:", port, sizeof port, 0))
            continue;
        char *end;
        unsigned long number = strtoul(port, &end, 10);
        if (*end || !port[0] || number < 1 || number > 65535) {
            acknowledge("Invalid port.\r\nUse 1 through 65535.");
            continue;
        }
        profile.port = (unsigned)number;
        if (!prompt("SSH username:", profile.user, sizeof profile.user, 0))
            continue;
        if (!prompt("Private key path (optional):\r\nBlank = password login.\r\nExample: "
                    "sd:/DSiSSH/id_rsa",
                    profile.key, sizeof profile.key, 0))
            continue;
        if (!profile_valid(&profile)) {
            acknowledge("Host and username are required.");
            continue;
        }
        char secret[256] = {0};
        if (!prompt(profile.key[0] ? "Private-key passphrase:\r\nLeave blank for none."
                                   : "SSH password:",
                    secret, sizeof secret, 1)) {
            memset(secret, 0, sizeof secret);
            continue;
        }
        if (selected < count)
            profiles[selected] = profile;
        else {
            if (count < 8)
                selected = count++;
            else
                selected = 7;
            profiles[selected] = profile;
        }
        if (profiles_save(profiles_path, profiles, count))
            acknowledge("Could not save connection profile.\r\nLogin can still continue.");
        queued = 0;
        SshHooks hooks = {tick, millis, status, trust, output, input, NULL};
        char error[256];
        /* Trust dialog runs before terminal input becomes active. */
        int result = ssh_run(&profile, secret, hosts_path, &hooks, NULL, error, sizeof error);
        volatile char *wipe = secret;
        for (size_t i = 0; i < sizeof secret; i++)
            wipe[i] = 0;
        session_active = 0;
        queued = 0;
        if (result < 0)
            acknowledge(error);
        else
            acknowledge("Disconnected.\r\nA: choose another host");
    }
    Wifi_DisconnectAP();
    Wifi_DisableWifi();
    return 0;
}
