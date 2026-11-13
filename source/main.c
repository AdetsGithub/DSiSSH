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
static char queue[512];
static size_t queued;
static int session_active;
static unsigned keys;
static int typed;
static const char *data_dir = "sd:/DSiSSH";
static char hosts_path[96], profiles_path[96];
/* ARM9 timers 0+1 are dedicated to a monotonic clock. They do not generate
 * IRQs and do not depend on a loader/driver preserving our VBlank handler.
 * Timer 2 belongs to libnds; DSWiFi reserves timer 3. */
static void clock_init(void) {
    TIMER0_CR = TIMER1_CR = 0;
    TIMER0_DATA = TIMER1_DATA = 0;
    TIMER1_CR = TIMER_ENABLE | TIMER_CASCADE;
    TIMER0_CR = TIMER_ENABLE | ClockDivider_1024;
}
static uint32_t millis(void *ctx) {
    (void)ctx;
    uint16_t hi, lo;
    do {
        hi = TIMER1_DATA;
        lo = TIMER0_DATA;
    } while (hi != TIMER1_DATA);
    uint32_t ticks = ((uint32_t)hi << 16) | lo;
    return (uint32_t)(((uint64_t)ticks * 1024000u) / BUS_CLOCK);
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
    /* Do not use stdio here. A worker can hold stdout/the libc lock while
     * waiting for hardware. Progress reporting must not wait for that lock. */
    consolePrintString("DSiSSH\n");
    consolePrintString(s);
    consolePrintChar('\n');
    if (session_active)
        consolePrintString("Y:Ctrl X:Alt R:Esc\nL+Up/Down: scrollback\nSTART: disconnect\n");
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
    cothread_yield_irq(IRQ_VBLANK);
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
    irqEnable(IRQ_VBLANK);
    clock_init();
    term_init(&terminal);
}
/* Filesystem initialization also talks to the ARM7. Label and bound it
 * independently so a storage stall cannot masquerade as a network stall. */
static volatile int sd_done, sd_ok;
static int sd_worker(void *unused) {
    (void)unused;
#ifdef DSISSH_SD_PREVIEW
    /* Regression: unlike a sleeping worker, this also holds stdout's lock. */
    flockfile(stdout);
    for (;;)
        cothread_yield_irq(IRQ_VBLANK);
#endif
    bool initialized = fatInitDefault();
    struct stat st;
    /* An old loader may call the console card "fat:" in argv. The SDK can
     * then report failure for the deliberately disabled DLDI mount even
     * though its native sd: mount succeeded. Use the explicit console drive. */
    if (initialized || stat("sd:/", &st) == 0) {
        mkdir(data_dir, 0777);
        sd_ok = stat(data_dir, &st) == 0 && S_ISDIR(st.st_mode);
    }
    sd_done = 1;
    return 0;
}
static int open_sd(void) {
    screen("DSiSSH startup-3\r\n\r\nOpening SD filesystem...\r\nTouch keys echo below.\r\n\r\n");
    sd_done = sd_ok = 0;
    cothread_t worker = cothread_create(sd_worker, NULL, 16 * 1024, 0);
    if (worker < 0) {
        acknowledge("Cannot create SD worker.\r\nPower off and restart.");
        return 0;
    }
    cothread_set_priority(worker, -1);
    uint32_t start = millis(NULL), last = start - 1000;
    while (!sd_done) {
        if (tick(NULL) < 0 || millis(NULL) - start >= 15000) {
            screen("SD filesystem did not finish.\r\n\r\nThis is before Wi-Fi starts.\r\nPower OFF "
                   "before retrying.\r\nTry launching DSiSSH directly\r\nfrom Unlaunch in DSi "
                   "mode.\r\n");
            status(NULL, "SD/ARM7 initialization stopped.\nPower OFF before retrying.");
            for (;;) {
                tick(NULL);
                if (typed > 0 && typed < 128) {
                    char c = (char)typed;
                    term_feed(&terminal, &c, 1);
                }
            }
        }
        if (typed > 0 && typed < 128) {
            char c = (char)typed;
            term_feed(&terminal, &c, 1);
        }
        if (millis(NULL) - last >= 1000) {
            char message[100];
            snprintf(message, sizeof message, "Opening SD (%lus)\nSTART: cancel",
                     (unsigned long)((millis(NULL) - start) / 1000));
            status(NULL, message);
            last = millis(NULL);
        }
    }
    while (!cothread_has_joined(worker))
        cothread_yield_irq(IRQ_VBLANK);
    cothread_delete(worker);
    if (!sd_ok)
        acknowledge("Cannot access or create DSiSSH\r\ndirectory on the console SD.");
    return sd_ok;
}

/* Library initialization can itself wait indefinitely for the ARM7. Run it on
 * a worker so UI and the watchdog keep running even before association starts.
 * A timed-out worker is never forcibly deleted: the driver may own locks. */
static volatile int wifi_init_done, wifi_init_ok;
static unsigned wifi_init_flags;
static char wifi_log_path[128];
static void wifi_log(const char *message) {
    FILE *file = fopen(wifi_log_path, "a");
    if (!file)
        return;
    fprintf(file, "%lu ms: %s\n", (unsigned long)millis(NULL), message);
    fclose(file);
}
static int wifi_init_worker(void *unused) {
    (void)unused;
#ifdef DSISSH_WIFI_PREVIEW
    /* Fault injection: emulate a driver waiting forever for an ARM7 reply. */
    for (;;)
        cothread_yield_irq(IRQ_VBLANK);
#else
    wifi_init_ok = Wifi_InitDefault(INIT_ONLY | wifi_init_flags);
#endif
    wifi_init_done = 1;
    return 0;
}
static void keyboard_test(void) {
    screen(
        "Keyboard test\r\n\r\nTouch keys to type below.\r\nSTART: return to Wi-Fi setup\r\n\r\n");
    status(NULL, "Keyboard test. START: back");
    while (tick(NULL) >= 0) {
        if (typed > 0 && typed < 128) {
            char c = (char)typed;
            if (c == '\n')
                text("\r\n");
            else
                term_feed(&terminal, &c, 1);
        }
    }
}
static int wifi_select_radio(void) {
    screen(
        "DSiSSH Wi-Fi setup\r\n\r\nA: DSi radio (WPA2)\r\nX: DS-compatible radio\r\nR: test touch "
        "keyboard\r\nSTART: exit\r\n\r\nDSi radio starts in 3 seconds.\r\n\r\nDS-compatible mode "
        "uses only\r\nexisting open/WEP networks.\r\nIt does not support WPA2.\r\n");
    status(NULL, "A: DSi  X: DS-compatible\nR: keyboard test  START: exit");
    uint32_t start = millis(NULL);
    while (millis(NULL) - start < 3000) {
        if (tick(NULL) < 0)
            return -1;
        if (keysHeld() & KEY_X)
            return 0;
        if (keysDown() & KEY_A)
            return 1;
        if (keysDown() & KEY_R) {
            keyboard_test();
            return wifi_select_radio();
        }
    }
    return 1;
}
static void wifi_progress(const char *stage, uint32_t start, int profiles, int networks) {
    char message[192];
    snprintf(message, sizeof message,
             "%s (%lus)\nSaved profiles: %d  APs: %d\nSTART: cancel\nTouch keys remain active.",
             stage, (unsigned long)((millis(NULL) - start) / 1000), profiles, networks);
    if (profiles < 0)
        snprintf(message, sizeof message,
                 "%s (%lus)\nWaiting for ARM7/driver.\nSTART: cancel\nTouch keys remain active.",
                 stage, (unsigned long)((millis(NULL) - start) / 1000));
    status(NULL, message);
}
static int wifi_start(void) {
    int dsi_radio = wifi_select_radio();
    if (dsi_radio < 0)
        return 0;
    snprintf(wifi_log_path, sizeof wifi_log_path, "%s/wifi-startup.log", data_dir);
    FILE *log = fopen(wifi_log_path, "w");
    if (log)
        fclose(log);
    else
        acknowledge("Cannot write startup log.\r\nCheck the SD lock switch.\r\nA: continue without "
                    "logging.");
    wifi_init_flags = dsi_radio ? WIFI_ATTEMPT_DSI_MODE : WIFI_DS_MODE_ONLY;
    wifi_log(dsi_radio ? "Radio: DSi/WPA2" : "Radio: DS-compatible");
    screen("Wi-Fi stage 1/2\r\nInitializing Wi-Fi hardware...\r\n\r\nA counter should keep "
           "moving.\r\nTouch keys echo below.\r\nSTART: cancel\r\n\r\n");
    wifi_log("Hardware/ARM7 initialization started");
    wifi_init_done = wifi_init_ok = 0;
    cothread_t worker = cothread_create(wifi_init_worker, NULL, 16 * 1024, 0);
    if (worker < 0) {
        acknowledge("Could not create Wi-Fi worker.\r\nPower off and restart.");
        return 0;
    }
    cothread_set_priority(worker, -1);
    uint32_t start = millis(NULL), last_progress = start - 1000;
    while (!wifi_init_done) {
        if (tick(NULL) < 0 || millis(NULL) - start >= 15000) {
            /* The ARM7 may also be unable to serve SD requests at this point.
             * Do not perform a blocking filesystem write on the watchdog path. */
            screen("Wi-Fi hardware did not finish.\r\n\r\nThe ARM7/driver startup stalled.\r\nThis "
                   "is before network login.\r\n\r\nPower OFF before retrying.\r\nOn next launch, "
                   "press X for\r\nDS-compatible radio if your\r\nnetwork already supports "
                   "it.\r\n\r\nLog: DSiSSH/wifi-startup.log\r\n");
            status(NULL, "Hardware initialization stopped.\nPower OFF before retrying.");
            /* Keep the UI alive; don't free a driver thread holding locks. */
            for (;;) {
                tick(NULL);
                if (typed > 0 && typed < 128) {
                    char c = (char)typed;
                    term_feed(&terminal, &c, 1);
                }
            }
        }
        if (typed > 0 && typed < 128) {
            char c = (char)typed;
            term_feed(&terminal, &c, 1);
        }
        if (millis(NULL) - last_progress >= 1000) {
            wifi_progress("Hardware init", start, -1, 0);
            last_progress = millis(NULL);
        }
    }
    /* Reap only an already completed worker; never cancel its driver calls. */
    while (!cothread_has_joined(worker))
        cothread_yield_irq(IRQ_VBLANK);
    cothread_delete(worker);
    if (!wifi_init_ok) {
        wifi_log("Hardware initialization returned failure");
        acknowledge("Wi-Fi initialization failed.\r\nPower off and restart.\r\nLog: "
                    "DSiSSH/wifi-startup.log");
        return 0;
    }
    int profiles = Wifi_GetData(WIFIGETDATA_NUMWFCAPS, 0, NULL);
    char message[160];
    snprintf(message, sizeof message, "Hardware ready; saved profiles: %d", profiles);
    wifi_log(message);
    if (profiles <= 0) {
        acknowledge("No saved Wi-Fi profiles found.\r\n\r\nConfigure a connection in\r\nDSi System "
                    "Settings. Unlaunch\r\nWi-Fi boot is a separate stack.\r\n\r\nLog: "
                    "DSiSSH/wifi-startup.log");
        return 0;
    }
    for (;;) {
        Wifi_AutoConnect();
        screen("Wi-Fi stage 2/2\r\nConnecting to saved network...\r\n\r\nTouch keys echo "
               "below.\r\nSTART: cancel\r\n\r\n");
        start = millis(NULL);
        last_progress = start - 1000;
        int previous = -1, state = ASSOCSTATUS_DISCONNECTED;
        while (millis(NULL) - start < 45000) {
            if (tick(NULL) < 0) {
                Wifi_DisconnectAP();
                wifi_log("Connection cancelled");
                return 0;
            }
            state = Wifi_AssocStatus();
            const char *name =
                state >= ASSOCSTATUS_DISCONNECTED && state <= ASSOCSTATUS_CANNOTCONNECT
                    ? ASSOCSTATUS_STRINGS[state]
                    : "Unknown state";
            if (state != previous) {
                snprintf(message, sizeof message, "Association state %d: %s", state, name);
                wifi_log(message);
                previous = state;
            }
            /* This client currently requires IPv4. Do not wait indefinitely for
             * DNS: numeric SSH hosts still work if DHCP supplied no DNS server. */
            uint32_t ip = Wifi_GetIP();
            if ((state == ASSOCSTATUS_ASSOCIATED || state == ASSOCSTATUS_ACQUIRINGDHCP) &&
                ip != 0 && ip != INADDR_NONE) {
                struct in_addr address = {.s_addr = ip};
                snprintf(message, sizeof message, "IPv4 ready: %s", inet_ntoa(address));
                wifi_log(message);
                status(NULL, message);
                return 1;
            }
            if (state == ASSOCSTATUS_CANNOTCONNECT)
                break;
            if (typed > 0 && typed < 128) {
                char c = (char)typed;
                term_feed(&terminal, &c, 1);
            }
            if (millis(NULL) - last_progress >= 1000) {
                wifi_progress(name, start, profiles, Wifi_GetNumAP());
                last_progress = millis(NULL);
            }
        }
        Wifi_DisconnectAP();
        snprintf(message, sizeof message, "Connection stopped in association state %d", state);
        wifi_log(message);
        screen("Wi-Fi connection stopped.\r\n\r\nA: retry saved profiles\r\nR: test "
               "keyboard\r\nSTART: exit\r\n\r\nCheck DSi System Settings and\r\n2.4 GHz network "
               "compatibility.\r\n\r\nLog: DSiSSH/wifi-startup.log\r\n");
        status(NULL, "A: retry  R: keyboard test\nSTART: exit");
        for (;;) {
            if (tick(NULL) < 0)
                return 0;
            if (keysDown() & KEY_A)
                break;
            if (keysDown() & KEY_R) {
                keyboard_test();
                screen("A: retry Wi-Fi\r\nSTART: exit");
            }
        }
    }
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
#if defined(DSISSH_SD_PREVIEW) || defined(DSISSH_DLDI_PREVIEW)
    data_dir = "/nonexistent";
    open_sd();
    return 0;
#endif
#ifdef DSISSH_WIFI_PREVIEW
    data_dir = "/nonexistent";
    wifi_start();
    return 0;
#endif
    screen("DSiSSH startup-3\r\nChecking launch mode...\r\n");
    status(NULL, "Checking DSi mode...");
    if (!isDSiMode()) {
        acknowledge("DSi mode required.\r\n\r\nIn TWiLight Menu++, select this\r\napplication, "
                    "press Y and choose\r\nDSi mode. Then launch again.\r\n");
        return 1;
    }
    if (!open_sd())
        return 1;
    snprintf(hosts_path, sizeof hosts_path, "%s/known_hosts", data_dir);
    snprintf(profiles_path, sizeof profiles_path, "%s/profiles.tsv", data_dir);
    /* Wi-Fi must initialize before Mbed TLS requests entropy from Wifi_Random. */
    if (!wifi_start())
        return 1;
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
