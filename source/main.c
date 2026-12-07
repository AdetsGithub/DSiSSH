#include "build_info.h"
#ifdef DSISSH_DEV_AGENT
#include "ddev_nds.h"
#include "dev_revision.h"
#include <errno.h>
static int development_main(void);
#endif
#include "button_input.h"
#include "selected_connect.h"
#include "selected_network.h"
#include "ssh_client.h"
#include "ssh_config.h"
#include "startup_log.h"
#include "terminal.h"
#include "touch_keyboard.h"
#include <dswifi9.h>
#include <fat.h>
#include <nds.h>
#include <nds/arm9/sdmmc.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static WifiProfile selected_network;
static int have_selected_network, use_selected_network;
static Terminal terminal;
static PrintConsole lower;
static TouchKeyboard touch_keyboard;
static TouchKeyboard *keyboard = &touch_keyboard;
static uint8_t glyphs[256][8];
static uint16_t colors[16];
static uint16_t *pixels;
static char queue[512];
static size_t queued;
static int session_active;
static int scroll_mode;
static unsigned keys, pressed, held, raw_buttons;
static ButtonBuffer button_buffer;
static uint32_t input_frames, button_events, touch_events;
static int typed;
static const char *data_dir = "sd:/DSiSSH";
static char hosts_path[96], profiles_path[96];
static char config_path[96], ssh_dir[96], config_user[SSH_USER_MAX];
static char config_aliases[SSH_CONFIG_HOSTS][SSH_HOST_MAX];
static int config_count;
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
    if (session_active) {
        char info[33];
        if (terminal.mouse_modes)
            snprintf(info, sizeof info, "%-32s", "Remote application");
        else
            snprintf(info, sizeof info, "History: %-5d / %-5d        ", terminal.view,
                     terminal.history_count);
        consoleSelect(&lower);
        consoleSetCursor(&lower, 0, 0);
        consoleSetColor(&lower, CONSOLE_CYAN);
        consolePrintString(info);
        consoleSetColor(&lower, CONSOLE_LIGHT_GRAY);
        consoleSetCursor(&lower, 0, 2);
        consoleSetColor(&lower, scroll_mode ? CONSOLE_LIGHT_GREEN : CONSOLE_GRAY);
        consolePrintString(scroll_mode ? "[Scroll ON ]  X: toggle          "
                                       : "[Scroll OFF]  X: toggle          ");
        consoleSetColor(&lower, CONSOLE_LIGHT_GRAY);
    }
    terminal.dirty = 0;
}
static void text(const char *s) {
    term_feed(&terminal, s, strlen(s));
}
/* Local UI styles always reset before returning to ordinary terminal text. */
static void heading(const char *s) {
    text("\033[96m");
    text(s);
    text("\033[0m");
}
static void menu_row(const char *s, int selected) {
    text(selected ? "\033[30;46m" : "\033[0m");
    /* Extend the selection to the right edge before the line advances. */
    text("\033[2K");
    text(s);
    text("\033[0m");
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
        scroll_mode = 0;
        term_init(&terminal);
    }
    consoleSelect(&lower);
    consoleClear();
    /* Do not use stdio here. A worker can hold stdout/the libc lock while
     * waiting for hardware. Progress reporting must not wait for that lock. */
    if (session_active) {
        terminal.dirty = 1;
    } else {
        consoleSetColor(&lower, CONSOLE_CYAN);
        consolePrintString(s);
        consoleSetColor(&lower, CONSOLE_LIGHT_GRAY);
    }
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
static void scroll_input(int delta) {
    char bytes[128];
    size_t n = term_scroll_input(&terminal, delta, bytes, sizeof bytes);
    enqueue(bytes, n);
}
static void sample_buttons(void) {
    button_input_sample(&button_buffer, ~REG_KEYINPUT);
}
static int tick(void *ctx) {
    (void)ctx;
    draw();
    cothread_yield_irq(IRQ_VBLANK);
    scanKeys();
    /* Snapshot input before any UI/library callback can change SDK latches.
     * ARM9 buttons are readable independently of ARM7 touch/FIFO delivery. */
    int old_ime = enterCriticalSection();
    raw_buttons = (~REG_KEYINPUT) & BUTTON_INPUT_MASK;
    button_input_refresh(&button_buffer, raw_buttons);
    ButtonEvent physical = button_input_take(&button_buffer);
    leaveCriticalSection(old_ime);
    unsigned sdk_held = keysHeld();
    held = (sdk_held & ~BUTTON_INPUT_MASK) | raw_buttons;
    pressed = (keysDown() & ~BUTTON_INPUT_MASK) | physical.pressed;
    /* SDK repeat state can lag the direct hardware snapshot. In particular,
     * stale A/B repeats must not reset a physical L+arrow scroll to live. */
    keys = (keysDownRepeat() & ~BUTTON_INPUT_MASK) | physical.keys | pressed;
    input_frames++;
#ifdef DSISSH_DEV_AGENT
    if (ddev_nds_enabled()) {
        ddev_nds_tick();
        unsigned x = 0, y = 0;
        ddev_nds_input(&held, &pressed, &x, &y);
        keys |= pressed;
        if (ddev_nds_testing() && (held & KEY_TOUCH)) {
            typed = touch_keyboard_update(keyboard, pressed & KEY_TOUCH, held & KEY_TOUCH, x, y);
            goto development_input_ready;
        }
    }
#endif
    touchPosition touch = {0};
    if (held & KEY_TOUCH)
        touchRead(&touch);
    typed =
        touch_keyboard_update(keyboard, pressed & KEY_TOUCH, held & KEY_TOUCH, touch.px, touch.py);
#ifdef DSISSH_DEV_AGENT
development_input_ready:
#endif
    if (pressed & ~KEY_TOUCH)
        button_events++;
    if (typed > 0)
        touch_events++;
    if (!session_active)
        return (pressed & KEY_START) ? -1 : 0;
    if (pressed & KEY_X) {
        scroll_mode = !scroll_mode;
        terminal.dirty = 1;
    }
    /* Keep a touch alternative to X for consoles with unreliable buttons. */
    if ((pressed & KEY_TOUCH) && touch.py < 32 && touch.px < 112) {
        scroll_mode = !scroll_mode;
        terminal.dirty = 1;
    }
    if (pressed & KEY_START)
        return -1;
    /* One press produces ETX even when the touch keyboard has a sticky Alt
     * modifier or ARM7 X/Y input isn't available. Keep the SSH session open. */
    if (pressed & KEY_SELECT) {
        enqueue("\003", 1);
        return 0;
    }
    if (keys & KEY_A) {
        enqueue("\r", 1);
        terminal.view = 0;
        terminal.dirty = 1;
    }
    if (keys & (KEY_B | KEY_R)) {
        enqueue("\033", 1);
        terminal.view = 0;
        terminal.dirty = 1;
    }
    if (keys & KEY_Y) {
        enqueue("\t", 1);
        terminal.view = 0;
        terminal.dirty = 1;
    }
    if (scroll_mode || (physical.held & KEY_L)) {
        /* Saved modifier bits qualify only the physical event captured
         * with them. Touch arrows below use the current hardware state. */
        unsigned scroll_keys = keys;
        if (pressed & KEY_L)
            scroll_keys |= physical.held;
        if (scroll_keys & KEY_UP)
            scroll_input(8);
        if (scroll_keys & KEY_DOWN)
            scroll_input(-8);
    } else {
        if (keys & KEY_UP)
            arrow('A');
        if (keys & KEY_DOWN)
            arrow('B');
        if (keys & KEY_RIGHT)
            arrow('C');
        if (keys & KEY_LEFT)
            arrow('D');
    }
    if (scroll_mode || (held & KEY_L)) {
        if (typed == DVK_UP)
            scroll_input(8);
        if (typed == DVK_DOWN)
            scroll_input(-8);
        if (typed == DVK_UP || typed == DVK_DOWN || typed == DVK_LEFT || typed == DVK_RIGHT)
            typed = 0;
    }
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
        if (keyboard->ctrlPressed || (held & KEY_Y)) {
            if (c >= 'a' && c <= 'z')
                c -= 32;
            if (c >= '@' && c <= '_')
                c &= 31;
            else if (c == ' ')
                c = 0;
        }
        if (keyboard->altPressed)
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
    status(NULL, "Type using touch keyboard.\nA/Enter: accept  B/START: cancel");
    for (;;) {
        term_init(&terminal);
        heading(label);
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
        if ((pressed & KEY_B) || c == 27)
            return 0;
        if ((pressed & KEY_A) || c == '\n' || c == '\r')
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
    screen("\033[93mNew SSH server\033[0m\r\n\r\n");
    text(host);
    text("\r\n\r\n");
    heading(fingerprint);
    text("\r\n\r\nCompare with your server's\r\nfingerprint before accepting.\r\n\r\nA: trust and "
         "save\r\nB: reject");
    draw();
    status(NULL, "Verify server fingerprint.\nA: accept  B: reject");
    for (;;) {
        if (tick(NULL) < 0)
            return 0;
        if (pressed & KEY_A)
            return 1;
        if (pressed & KEY_B)
            return 0;
    }
}
static void acknowledge(const char *msg) {
    status(NULL, "A: continue");
    screen(msg);
    while (1) {
        tick(NULL);
        if (pressed & KEY_A)
            break;
    }
}
static void acknowledge_error(const char *msg) {
    status(NULL, "Attention  A: continue");
    term_init(&terminal);
    text("\033[91m");
    text(msg);
    text("\033[0m");
    draw();
    do {
        tick(NULL);
    } while (!(pressed & KEY_A));
}
static int choose_profile(SshProfile *list, int count) {
    /* A first-time user has nothing to select. Open the host field while the
     * on-screen keyboard is visible rather than silently discarding typing. */
    if (!count && !config_count)
        return 0;
    int sel = 0;
    for (;;) {
        term_init(&terminal);
        heading("DSiSSH - choose host\r\n\r\n");
        int total = count + config_count;
        /* Scroll a long host list while keeping controls visible. */
        int first = sel >= 15 ? sel - 14 : 0;
        for (int i = first; i < total && i < first + 16; i++) {
            char line[200];
            if (i < count)
                snprintf(line, sizeof line, "%c %.10s@%.17s\r\n", sel == i ? '>' : ' ',
                         list[i].user, list[i].host);
            else
                snprintf(line, sizeof line, "%c %.28s\r\n", sel == i ? '>' : ' ',
                         config_aliases[i - count]);
            menu_row(line, sel == i);
        }
        menu_row(sel == total ? "> New connection\r\n" : "  New connection\r\n", sel == total);
        text("\r\nD-pad: select\r\nTouch Enter: open/edit\r\n");
        draw();
        status(NULL, "Up/Down: select\nA or touch Enter: open/edit\nSTART: quit");
        if (tick(NULL) < 0)
            return -1;
        if ((keys & KEY_UP) || typed == DVK_UP)
            sel = (sel + total) % (total + 1);
        if ((keys & KEY_DOWN) || typed == DVK_DOWN)
            sel = (sel + 1) % (total + 1);
        if ((pressed & KEY_A) || typed == '\n' || typed == '\r')
            return sel;
    }
}
static void init_ui(void) {
    videoSetMode(MODE_0_2D);
    videoSetModeSub(MODE_5_2D);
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
    /* Static RGB5 theme: retain ANSI colour meanings without extra draw work. */
    static const uint8_t theme[16][3] = {
        {2, 3, 4},    {25, 9, 10},  {11, 24, 16}, {27, 22, 12}, {12, 17, 27}, {22, 14, 25},
        {10, 23, 25}, {26, 27, 28}, {13, 15, 17}, {31, 14, 14}, {16, 29, 20}, {31, 27, 17},
        {17, 22, 31}, {28, 19, 31}, {16, 29, 30}, {30, 31, 31},
    };
    for (int i = 0; i < 16; i++)
        colors[i] = RGB15(theme[i][0], theme[i][1], theme[i][2]) | BIT(15);
    /* The bitmap occupies the first 48 KiB on screen. Console tiles start
     * at 64 KiB; its map uses the off-screen tail of the bitmap at 62 KiB. */
    int keyboard_bg = bgInitSub(3, BgType_Bmp8, BgSize_B8_256x256, 0, 0);
    consoleInit(&lower, 0, BgType_Text4bpp, BgSize_T_256x256, 31, 4, false, true);
    consoleSetWindow(&lower, 0, 0, 32, 4);
    bgSetPriority(lower.bgId, 0);
    bgSetPriority(keyboard_bg, 1);
    /* The SDK font uses entry 15 of each 16-colour palette bank. */
    for (int i = 0; i < 16; i++)
        BG_PALETTE_SUB[i * 16 + 15] = colors[i];
    BG_PALETTE_SUB[0] = colors[0];
    BG_PALETTE_SUB[16] = RGB15(2, 3, 4);    /* Key gutters */
    BG_PALETTE_SUB[17] = RGB15(7, 9, 12);   /* Letter keys */
    BG_PALETTE_SUB[18] = RGB15(10, 13, 17); /* Function keys */
    BG_PALETTE_SUB[19] = RGB15(7, 22, 20);  /* Latched modifier */
    BG_PALETTE_SUB[20] = RGB15(29, 23, 12); /* Press feedback */
    BG_PALETTE_SUB[21] = RGB15(28, 29, 30); /* Key labels */
    touch_keyboard_init(keyboard, bgGetGfxPtr(keyboard_bg), glyphs);
    keysSetRepeat(BUTTON_INPUT_DELAY, BUTTON_INPUT_REPEAT);
    irqSet(IRQ_VBLANK, sample_buttons);
    irqEnable(IRQ_VBLANK);
    clock_init();
    term_init(&terminal);
}
/* Filesystem initialization also talks to the ARM7. Label and bound it
 * independently so a storage stall cannot masquerade as a network stall. */
static volatile int sd_done, sd_ok;
static volatile unsigned sd_flags = 0xff;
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
        if (sd_ok)
            sd_flags = sdmmc_GetDiskStatus();
        if (sd_ok)
            have_selected_network =
                !wn_read_selection("sd:/DSiWiFi/selected-network.conf", &selected_network);
    }
    sd_done = 1;
    return 0;
}
static int open_sd(void) {
    screen("DSiSSH " DSISSH_BUILD
           "\r\n\r\nOpening SD filesystem...\r\nTouch keys echo below.\r\n\r\n");
    sd_done = sd_ok = 0;
    cothread_t worker = cothread_create(sd_worker, NULL, 16 * 1024, 0);
    if (worker < 0) {
        acknowledge_error("Cannot create SD worker.\r\nPower off and restart.");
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
        acknowledge_error("Cannot access or create DSiSSH\r\ndirectory on the console SD.");
    return sd_ok;
}

/* Library initialization can itself wait indefinitely for the ARM7. Run it on
 * a worker so UI and the watchdog keep running even before association starts.
 * A timed-out worker is never forcibly deleted: the driver may own locks. */
static volatile int wifi_init_done, wifi_init_ok;
static unsigned wifi_init_flags;
static char wifi_log_path[128];
static StartupLog wifi_trace;
static StartupLog checkpoint;
static cothread_t checkpoint_worker = -1;
static volatile int checkpoint_done, checkpoint_result;
static uint32_t checkpoint_at;
static int checkpoint_saved;
static int save_checkpoint(void *unused) {
    (void)unused;
    checkpoint_result = startup_log_flush(&checkpoint);
    checkpoint_done = 1;
    return 0;
}
/* A private snapshot belongs to the writer until it joins. The UI only
 * appends to wifi_trace, so a blocked SD request cannot block input or race
 * with the buffer being written. Never launch a second outstanding write. */
static void poll_checkpoint(int force) {
    /* Preserve a forced request even when the previous write is still busy. */
    if (force)
        checkpoint_at = millis(NULL) - 5000;
    if (checkpoint_worker >= 0) {
        if (!checkpoint_done || !cothread_has_joined(checkpoint_worker))
            return;
        cothread_delete(checkpoint_worker);
        checkpoint_worker = -1;
        if (checkpoint_result) {
            wifi_trace.writable = 0;
            wifi_trace.error = checkpoint.error;
        } else
            checkpoint_saved = 1;
    }
    if (!wifi_trace.writable || !wifi_trace.used || (!force && millis(NULL) - checkpoint_at < 5000))
        return;
    checkpoint = wifi_trace;
    checkpoint_done = 0;
    checkpoint_worker = cothread_create(save_checkpoint, NULL, 16 * 1024, 0);
    if (checkpoint_worker < 0)
        return;
    wifi_trace.used = 0;
    wifi_trace.truncated = 0;
    checkpoint_at = millis(NULL);
}
static const char *checkpoint_status(void) {
    if (!wifi_trace.writable)
        return "unavailable";
    if (checkpoint_worker >= 0)
        return "saving";
    if (wifi_trace.used)
        return "pending";
    return checkpoint_saved ? "saved" : "header only";
}
static void flush_trace_on_exit(void) {
    poll_checkpoint(1);
    uint32_t start = millis(NULL);
    while (checkpoint_worker >= 0 && millis(NULL) - start < 2000) {
        tick(NULL);
        poll_checkpoint(1);
    }
    /* Never exit through libc while a storage worker still owns its locks. */
    if (checkpoint_worker >= 0) {
        screen("SD log write did not return.\r\nPower OFF before removing SD.\r\n");
        for (;;)
            tick(NULL);
    }
}
static void wifi_log(const char *message) {
    /* No filesystem calls while radio initialization/scanning is active. */
    startup_log_append(&wifi_trace, millis(NULL), message);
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
        "keyboard\r\nSTART: exit\r\n\r\nDSi radio starts in 8 seconds.\r\n\r\nDS-compatible mode "
        "uses only\r\nexisting open/WEP networks.\r\nIt does not support WPA2.\r\n");
    status(NULL, "A: DSi  X: DS-compatible\nR: keyboard test  START: exit");
    uint32_t start = millis(NULL);
    while (millis(NULL) - start < 8000) {
        if (tick(NULL) < 0)
            return -1;
        char message[160];
        snprintf(message, sizeof message,
                 "A: DSi/WPA2  X: DS mode\nR: keyboard test  START: exit\nButtons:%03x "
                 "Touch:%lu\nAuto DSi in %lus",
                 raw_buttons, (unsigned long)touch_events,
                 (unsigned long)(8 - (millis(NULL) - start) / 1000));
        status(NULL, message);
        if (held & KEY_X)
            return 0;
        if (pressed & KEY_A)
            return 1;
        if (pressed & KEY_R) {
            keyboard_test();
            return wifi_select_radio();
        }
    }
    return 1;
}
static void wifi_progress(const char *stage, uint32_t start, int profiles, int networks) {
    char message[192];
    snprintf(message, sizeof message,
             "%s (%lus)\nProfiles: %d  APs: %d\nButtons:%03x Touch:%lu\nLog: %s  START: cancel",
             stage, (unsigned long)((millis(NULL) - start) / 1000), profiles, networks, raw_buttons,
             (unsigned long)touch_events, checkpoint_status());
    if (profiles < 0)
        snprintf(message, sizeof message,
                 "%s (%lus)\nWaiting for ARM7/driver.\nSTART: cancel\nTouch keys remain active.",
                 stage, (unsigned long)((millis(NULL) - start) / 1000));
    status(NULL, message);
}
/* All driver/IP queries stay off the UI thread, including the first scan.
 * A stalled driver call must not prevent input or the connection deadline. */
static volatile int connection_done, connection_cancel, connection_result;
static volatile int connection_state, connection_call, connection_aps;
static volatile int connection_known, connection_compatible;
static volatile uint32_t connection_ip, connection_polls;
static int selected_connection_wait(void *unused) {
    (void)unused;
    cothread_yield_irq(IRQ_VBLANK);
    return connection_cancel;
}
static int connection_worker(void *unused) {
    (void)unused;
    connection_call = 1;
#ifndef DSISSH_CONNECT_PREVIEW
    if (use_selected_network) {
        int result = wn_connect_start(&selected_network, millis, selected_connection_wait, NULL);
        if (result) {
            connection_result = -1;
            connection_done = 1;
            return 0;
        }
    } else
        Wifi_AutoConnect();
#endif
    while (!connection_cancel) {
        connection_call = 2;
#ifdef DSISSH_CONNECT_PREVIEW
        int state = ASSOCSTATUS_SEARCHING;
#else
        int state = Wifi_AssocStatus();
#endif
        connection_state = state;
        connection_call = 3;
#ifdef DSISSH_CONNECT_PREVIEW
        uint32_t ip = 0;
#else
        uint32_t ip = Wifi_GetIP();
#endif
        connection_ip = ip;
        connection_call = 4;
#ifdef DSISSH_CONNECT_PREVIEW
        connection_aps = 3;
#else
        connection_aps = Wifi_GetNumAP();
#endif
        connection_polls++;
#ifndef DSISSH_CONNECT_PREVIEW
        if (connection_polls % 60 == 1) {
            int known = 0, compatible = 0;
            for (int i = 0; i < connection_aps; i++) {
                Wifi_AccessPoint ap;
                if (Wifi_GetAPData(i, &ap) != WIFI_RETURN_OK)
                    continue;
                known += !!(ap.flags & WFLAG_APDATA_CONFIG_IN_WFC);
                compatible += !!(ap.flags & WFLAG_APDATA_COMPATIBLE);
            }
            connection_known = known;
            connection_compatible = compatible;
        }
#endif
        connection_call = 0;
        if ((state == ASSOCSTATUS_ASSOCIATED || state == ASSOCSTATUS_ACQUIRINGDHCP) && ip != 0 &&
            ip != INADDR_NONE) {
            connection_result = 1;
            break;
        }
        if (state == ASSOCSTATUS_CANNOTCONNECT) {
            connection_result = -1;
            break;
        }
        cothread_yield_irq(IRQ_VBLANK);
    }
#ifndef DSISSH_CONNECT_PREVIEW
    if (connection_result != 1)
        Wifi_DisconnectAP();
#endif
    connection_done = 1;
    return 0;
}
static const char *connection_name(void) {
    switch (connection_call) {
    case 1:
        return "Starting network scan";
    case 2:
        return "Checking AP status";
    case 3:
        return "Checking IPv4 address";
    case 4:
        return "Checking visible networks";
    }
    int state = connection_state;
    return state >= ASSOCSTATUS_DISCONNECTED && state <= ASSOCSTATUS_CANNOTCONNECT
               ? ASSOCSTATUS_STRINGS[state]
               : "Waiting for network";
}
static int connect_saved(int profiles) {
    connection_done = connection_cancel = connection_result = 0;
    connection_state = ASSOCSTATUS_DISCONNECTED;
    connection_call = 1;
    connection_ip = connection_polls = 0;
    connection_aps = 0;
    connection_known = connection_compatible = 0;
    screen("Wi-Fi stage 2/2\r\nConnecting to saved network...\r\n\r\nTouch keys echo "
           "below.\r\nSTART: cancel\r\n\r\n");
    uint32_t start = millis(NULL), last = start, last_trace = start - 5000;
    wifi_progress("Starting network scan", start, profiles, 0);
    cothread_t worker = cothread_create(connection_worker, NULL, 16 * 1024, 0);
    if (worker < 0) {
        acknowledge_error("Cannot create connection worker.");
        return 0;
    }
    int cancelled = 0, previous = -1;
#ifdef DSISSH_CONNECT_PREVIEW
    const uint32_t deadline = 5000;
#else
    const uint32_t deadline = 45000;
#endif
    while (!connection_done && millis(NULL) - start < deadline) {
        if (tick(NULL) < 0) {
            cancelled = 1;
            break;
        }
        if (typed > 0 && typed < 128) {
            char c = (char)typed;
            term_feed(&terminal, &c, 1);
        }
        if (pressed & ~KEY_TOUCH) {
            char entry[40];
            snprintf(entry, sizeof entry, "[buttons %03x] ", pressed & ~KEY_TOUCH);
            text(entry);
        }
        int state = connection_state;
        if (state != previous) {
            char entry[120];
            snprintf(entry, sizeof entry, "Association state %d, poll %lu", state,
                     (unsigned long)connection_polls);
            wifi_log(entry);
            previous = state;
        }
        if (millis(NULL) - last_trace >= 5000) {
            char entry[220];
            snprintf(entry, sizeof entry,
                     "Scan: state=%d call=%d APs=%d known=%d compatible=%d polls=%lu frames=%lu "
                     "buttons=%lu raw=%03x "
                     "touch=%lu ip=%08lx",
                     state, connection_call, connection_aps, connection_known,
                     connection_compatible, (unsigned long)connection_polls,
                     (unsigned long)input_frames, (unsigned long)button_events, raw_buttons,
                     (unsigned long)touch_events, (unsigned long)connection_ip);
            wifi_log(entry);
            last_trace = millis(NULL);
        }
        poll_checkpoint(0);
        if (millis(NULL) - last >= 250) {
            wifi_progress(connection_name(), start, profiles, connection_aps);
            last = millis(NULL);
        }
    }
    if (!connection_done) {
        connection_cancel = 1;
        uint32_t stop = millis(NULL);
        status(NULL, "Stopping network worker...");
        while (!connection_done && millis(NULL) - stop < 500)
            tick(NULL);
        if (!connection_done) {
            char failure[256];
            snprintf(failure, sizeof failure,
                     "Wi-Fi driver call stalled:\r\n%s\r\n\r\nThe UI is still running.\r\nPower "
                     "OFF before retrying.\r\n",
                     connection_name());
            screen(failure);
            status(NULL, "Driver did not return.\nPower OFF before retrying.");
            for (;;) {
                tick(NULL);
                if (typed > 0 && typed < 128) {
                    char c = (char)typed;
                    term_feed(&terminal, &c, 1);
                }
            }
        }
    }
    while (!cothread_has_joined(worker))
        cothread_yield_irq(IRQ_VBLANK);
    cothread_delete(worker);
    if (connection_result == 1) {
        struct in_addr address = {.s_addr = connection_ip};
        char entry[80];
        snprintf(entry, sizeof entry, "IPv4 ready: %s", inet_ntoa(address));
        wifi_log(entry);
        status(NULL, entry);
        return 1;
    }
    wifi_log(cancelled ? "Connection cancelled" : "Connection failed or timed out");
    char summary[160];
    snprintf(summary, sizeof summary,
             "Final: state=%d APs=%d known=%d compatible=%d frames=%lu buttons=%lu touch=%lu",
             connection_state, connection_aps, connection_known, connection_compatible,
             (unsigned long)input_frames, (unsigned long)button_events,
             (unsigned long)touch_events);
    wifi_log(summary);
    poll_checkpoint(1);
    return cancelled ? 0 : -1;
}

static int connection_retry(void) {
    screen("Wi-Fi connection stopped.\r\n\r\nA: retry saved profiles\r\nR: test "
           "keyboard\r\nSTART: exit\r\n\r\nCheck DSi System Settings and\r\n2.4 GHz network "
           "compatibility.\r\n\r\nLog: DSiSSH/wifi-startup.log\r\n");
    if (!connection_aps)
        text("No access points detected.\r\n");
    else
        text("APs seen; check saved settings.\r\n");
    for (;;) {
        if (tick(NULL) < 0)
            return 0;
        poll_checkpoint(0);
        char message[160];
        snprintf(message, sizeof message,
                 "A: retry  R: keyboard test\nSTART: exit\nButtons:%03x Touch:%lu\nLog: %s",
                 raw_buttons, (unsigned long)touch_events, checkpoint_status());
        status(NULL, message);
        if (pressed & KEY_A)
            return 1;
        if (pressed & KEY_R) {
            keyboard_test();
            screen("A: retry Wi-Fi\r\nSTART: exit");
        }
    }
}

static int wifi_start(void) {
    int dsi_radio = wifi_select_radio();
    if (dsi_radio < 0)
        return 0;
    snprintf(wifi_log_path, sizeof wifi_log_path, "%s/wifi-startup.log", data_dir);
    if (startup_log_init(&wifi_trace, wifi_log_path)) {
        char error[256];
        snprintf(error, sizeof error,
                 "Startup logging unavailable.\r\nError %d: %s\r\nNative SD flags: "
                 "0x%02x\r\n\r\nA: continue without logging.",
                 wifi_trace.error, strerror(wifi_trace.error), sd_flags);
        acknowledge_error(error);
    }
    use_selected_network = have_selected_network && dsi_radio;
    wifi_init_flags = dsi_radio ? WIFI_ATTEMPT_DSI_MODE : WIFI_DS_MODE_ONLY;
    wifi_log(dsi_radio ? "Radio: DSi/WPA2" : "Radio: DS-compatible");
    screen("Wi-Fi stage 1/2\r\nInitializing Wi-Fi hardware...\r\n\r\nA counter should keep "
           "moving.\r\nTouch keys echo below.\r\nSTART: cancel\r\n\r\n");
    wifi_log("Hardware/ARM7 initialization started");
    wifi_init_done = wifi_init_ok = 0;
    cothread_t worker = cothread_create(wifi_init_worker, NULL, 16 * 1024, 0);
    if (worker < 0) {
        acknowledge_error("Could not create Wi-Fi worker.\r\nPower off and restart.");
        return 0;
    }
    /* lwIP threads inherit this worker's priority: keep it at main's 0. */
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
        acknowledge_error("Wi-Fi initialization failed.\r\nPower off and restart.\r\nLog: "
                          "DSiSSH/wifi-startup.log");
        return 0;
    }
    int profiles = Wifi_GetData(WIFIGETDATA_NUMWFCAPS, 0, NULL);
    char message[160];
    snprintf(message, sizeof message, "Hardware ready; saved profiles: %d", profiles);
    wifi_log(message);
    poll_checkpoint(1);
    if (profiles <= 0 && !use_selected_network) {
        acknowledge_error(
            "No saved Wi-Fi profiles found.\r\n\r\nConfigure a connection in\r\nDSi System "
            "Settings. Unlaunch\r\nWi-Fi boot is a separate stack.\r\n\r\nLog: "
            "DSiSSH/wifi-startup.log");
        return 0;
    }
    for (;;) {
        int result = connect_saved(profiles);
        if (result >= 0)
            return result;
        if (use_selected_network) {
            use_selected_network = 0;
            wifi_log("DSiWiFi selection failed; trying firmware profiles");
            if (profiles > 0)
                continue;
        }
        if (!connection_retry())
            return 0;
        use_selected_network = have_selected_network && dsi_radio;
    }
}

#ifdef DSISSH_NET_PREVIEW
static int busy_packet_worker(void *unused) {
    (void)unused;
    /* Model an update thread with an inexhaustible queue of radio events. */
    for (;;)
        cothread_yield();
    return 0;
}
static void network_scheduling_preview(void) {
    screen(
        "Wi-Fi stage 2/2 test\r\nAlways-ready packet worker\r\n\r\nTouch keys echo below.\r\n\r\n");
    status(NULL, "Network work (0s)\nSTART: cancel");
    cothread_t worker = cothread_create(busy_packet_worker, NULL, 8192, 0);
    if (worker < 0) {
        acknowledge_error("Could not create test worker.");
        return;
    }
    cothread_set_priority(worker, 32); /* The pinned DSWiFi request. */
    uint32_t start = millis(NULL), last = start;
    while (millis(NULL) - start < 10000) {
        if (tick(NULL) < 0)
            break;
        if (typed > 0 && typed < 128) {
            char c = (char)typed;
            term_feed(&terminal, &c, 1);
        }
        if (millis(NULL) - last >= 250) {
            char message[100];
            snprintf(message, sizeof message,
                     "Network work (%lus)\nWorker priority: %d\nSTART: cancel",
                     (unsigned long)((millis(NULL) - start) / 1000), cothread_get_priority(worker));
            status(NULL, message);
            last = millis(NULL);
        }
    }
    cothread_delete(worker);
    screen("Network scheduling test passed.\r\n\r\nThe UI received CPU time while\r\nthe packet "
           "worker stayed busy.\r\n\r\nTouch keys echo below.\r\n\r\n");
    status(NULL, "10-second deadline completed.\nSTART: exit");
    while (tick(NULL) >= 0) {
        if (typed > 0 && typed < 128) {
            char c = (char)typed;
            term_feed(&terminal, &c, 1);
        }
    }
}
#endif

static int choose_identity(SshEndpoint *endpoint, const char *suggested) {
    if (endpoint->explicit_identities || !endpoint->identity_count)
        return 1;
    int selected = 0;
    for (int i = 0; i < endpoint->identity_count; i++) {
        const char *base = strrchr(endpoint->identities[i], '/');
        base = base ? base + 1 : endpoint->identities[i];
        if (!strcasecmp(base, endpoint->alias)) {
            selected = i;
            break;
        }
        if (suggested && !strcmp(suggested, endpoint->identities[i]))
            selected = i;
    }
    for (;;) {
        term_init(&terminal);
        heading("Choose SSH identity for\r\n");
        text(endpoint->alias);
        text("\r\nNo IdentityFile in this rule.\r\n\r\n");
        for (int i = 0; i < endpoint->identity_count; i++) {
            const char *base = strrchr(endpoint->identities[i], '/');
            char line[80];
            snprintf(line, sizeof line, "%c %.28s\r\n", selected == i ? '>' : ' ',
                     base ? base + 1 : endpoint->identities[i]);
            menu_row(line, selected == i);
        }
        draw();
        status(NULL, "Up/Down: choose identity\nA or touch Enter: use key\nSTART: cancel");
        if (tick(NULL) < 0)
            return 0;
        if ((keys & KEY_UP) || typed == DVK_UP)
            selected = (selected + endpoint->identity_count - 1) % endpoint->identity_count;
        if ((keys & KEY_DOWN) || typed == DVK_DOWN)
            selected = (selected + 1) % endpoint->identity_count;
        if ((pressed & KEY_A) || typed == '\n' || typed == '\r') {
            char path[SSH_KEY_MAX];
            strcpy(path, endpoint->identities[selected]);
            strcpy(endpoint->identities[0], path);
            endpoint->identity_count = 1;
            return 1;
        }
    }
}
static int credential_prompt(void *ctx, const char *host, const char *user, const char *question,
                             int echo, char *response, size_t size) {
    (void)ctx;
    char label[384];
    snprintf(label, sizeof label, "Authentication for\r\n%s@%s\r\n\r\n%s", user, host, question);
    response[0] = 0;
    return prompt(label, response, size, !echo);
}
static void connect_config(const char *alias) {
    SshRoute *route = calloc(1, sizeof *route);
    if (!route) {
        acknowledge_error("Out of memory.");
        return;
    }
    SshHooks hooks = {tick, millis, status, trust, output, input, NULL, credential_prompt};
    char error[256];
    status(NULL, "Resolving SSH config...\nChecking LAN reachability...");
    if (ssh_config_route(config_path, ssh_dir, config_user, alias, ssh_probe_tcp, &hooks, route,
                         error, sizeof error)) {
        acknowledge_error(error);
        free(route);
        return;
    }
    if (pressed & KEY_START) {
        free(route);
        return;
    }
    for (int i = 0; i < route->count; i++) {
        const char *suggested = i && route->endpoint[i - 1].identity_count
                                    ? route->endpoint[i - 1].identities[0]
                                    : NULL;
        if (!choose_identity(&route->endpoint[i], suggested)) {
            free(route);
            return;
        }
    }
    /* Encrypted OpenSSH identities ask for a passphrase after each hop's
     * host-key check. Passphrases are never saved with the imported config. */
    queued = 0;
    int rc = ssh_run_route(route, "", hosts_path, &hooks, NULL, error, sizeof error);
    session_active = 0;
    queued = 0;
    free(route);
    if (rc < 0)
        acknowledge_error(error);
    else
        acknowledge("Disconnected.\r\nA: choose another host");
}

#ifdef DSISSH_SCROLL_PREVIEW
static void scroll_app_draw(int offset) {
    for (int row = 0; row < TERM_ROWS; row++) {
        char line[64];
        snprintf(line, sizeof line, "\033[%d;1H\033[2KApp transcript line %03d", row + 1,
                 100 - TERM_ROWS - offset + row);
        text(line);
    }
}
#endif

int main(void) {
    init_ui();
#ifdef DSISSH_SCROLL_PREVIEW
    status(NULL, "Connected. Scroll regression");
    for (int row = 0; row < 100; row++) {
        char line[40];
        snprintf(line, sizeof line, "Shell line %03d\r\n", row);
        text(line);
    }
    int app = 0, offset = 0;
    while (tick(NULL) >= 0) {
        char bytes[512];
        int n = input(NULL, bytes, sizeof bytes);
        for (int i = 0; i < n;) {
            if (bytes[i] == '\r') {
                app = 1;
                offset = 0;
                text("\033[?1049h\033[?1007l\033[?1000h\033[?1002h\033[?1003h\033[?1006h");
                scroll_app_draw(offset);
                i++;
            } else if (bytes[i] == 3 || (bytes[i] == 27 && n == 1)) {
                app = 0;
                text("\033[?1003l\033[?1002l\033[?1000l\033[?1006l\033[?1049l");
                i++;
            } else if (app && i + 11 <= n &&
                       (!memcmp(bytes + i, "\033[<64;16;8M", 11) ||
                        !memcmp(bytes + i, "\033[<65;16;8M", 11))) {
                offset += bytes[i + 4] == '4' ? 1 : -1;
                if (offset < 0)
                    offset = 0;
                if (offset > 100 - TERM_ROWS)
                    offset = 100 - TERM_ROWS;
                scroll_app_draw(offset);
                i += 11;
            } else if (i + 3 <= n && bytes[i] == 27 && bytes[i + 1] == '[' && bytes[i + 2] >= 'A' &&
                       bytes[i + 2] <= 'D') {
                char line[48];
                snprintf(line, sizeof line, "\033[24;1H\033[2KRemote arrow: %c", bytes[i + 2]);
                text(line);
                i += 3;
            } else {
                text("\033[HUNEXPECTED REMOTE INPUT");
                i++;
            }
        }
        draw();
        /* Deliberately service input only twice per second. The actual
         * button sampler must retain short chords during this gap. */
        for (int frame = 0; frame < 30; frame++)
            cothread_yield_irq(IRQ_VBLANK);
    }
    return 0;
#endif
#ifdef DSISSH_RESTORE_PREVIEW
    screen("Terminal exit regression\r\n");
    for (int row = 9; row < 23; row++) {
        char line[80];
        snprintf(line, sizeof line, "\033[%d;1Happlication output row %d", row + 1, row + 1);
        text(line);
    }
    text("\033[?25l");
    status(NULL, "Simulated application output\nReturning to shell in 3s...");
    uint32_t replay_start = millis(NULL);
    while (millis(NULL) - replay_start < 3000)
        tick(NULL);
    /* Clean up below the application's last output, then pop keyboard mode.
     * A parser confusing that pop with cursor restore resumes at row 1. */
    text("\033[18;1H\033[J\033[<u\033[?25hremote$ ");
    status(NULL, "Shell prompt follows output.\nNo old UI below prompt.\nSTART: exit");
    while (tick(NULL) >= 0) {
    }
    return 0;
#endif
#ifdef DSISSH_AUTH_PREVIEW
    char preview_secret[256] = {0};
    if (!credential_prompt(NULL, "gateway.example", "gateway-user",
                           "Private-key passphrase:\r\ndsi_gateway", 0, preview_secret,
                           sizeof preview_secret))
        return 0;
    volatile char *wipe = preview_secret;
    for (size_t i = 0; i < sizeof preview_secret; i++)
        wipe[i] = 0;
    if (!credential_prompt(NULL, "target.example", "target-user",
                           "Private-key passphrase:\r\ndsi_target", 0, preview_secret,
                           sizeof preview_secret))
        return 0;
    for (size_t i = 0; i < sizeof preview_secret; i++)
        wipe[i] = 0;
    screen("Authentication prompt test done.\r\nSecrets cleared from app buffer.\r\n");
    while (tick(NULL) >= 0) {
    }
    return 0;
#endif
#ifdef DSISSH_CONFIG_PREVIEW
    config_count = 9;
    for (int i = 0; i < config_count; i++)
        snprintf(config_aliases[i], SSH_HOST_MAX, "configured-host-%d", i + 1);
    SshProfile unused = {0};
    if (choose_profile(&unused, 0) < 0)
        return 0;
    SshEndpoint example = {.identity_count = 2};
    strcpy(example.alias, "configured-host-1");
    strcpy(example.identities[0], "sd:/DSiSSH/ssh/key-one");
    strcpy(example.identities[1], "sd:/DSiSSH/ssh/key-two");
    if (!choose_identity(&example, NULL))
        return 0;
    screen("Selected identity:\r\n");
    text(example.identities[0]);
    while (tick(NULL) >= 0) {
    }
    return 0;
#endif
#ifdef DSISSH_INPUT_PREVIEW
    status(NULL, "Connected. Input byte test");
    screen("Input byte test\r\nCtrl, then c: expect 03\r\nSELECT: expect 03\r\nY: expect 09\r\n"
           "X: toggle scrolling\r\nA: 0D  B/R: 1B\r\nL+Up/Down: local history\r\n\r\n");
    /* Exercise output above reserved footer rows, as used by terminal apps. */
    text("\033[1;22r\033[H");
    for (int row = 0; row < 40; row++) {
        char line[40];
        snprintf(line, sizeof line, "History line %02d\r\n", row);
        text(line);
    }
    text("\033[r\033[22;1H");
    text("A:0D B/R:1B Y:09 SELECT:03\r\n");
    while (tick(NULL) >= 0) {
        char bytes[512];
        int n = input(NULL, bytes, sizeof bytes);
        for (int i = 0; i < n; i++) {
            char hex[8];
            snprintf(hex, sizeof hex, "%02X ", (unsigned char)bytes[i]);
            text(hex);
        }
    }
    return 0;
#endif
#ifdef DSISSH_FORM_PREVIEW
    SshProfile preview_profiles[1] = {{.host = "saved.example", .user = "test", .port = 22}};
    /* Same chooser/prompt path as the application, without SD or radio. */
    int preview_count = 0;
    for (;;) {
        if (choose_profile(preview_profiles, preview_count) < 0)
            return 0;
        char host[96] = {0};
        if (!prompt("Host name or IPv4 address:", host, sizeof host, 0))
            return 0;
        screen("Host accepted:\r\n");
        text(host);
        text("\r\n\r\nA: saved-host menu\r\n");
        do {
            if (tick(NULL) < 0)
                return 0;
        } while (!(pressed & KEY_A));
        preview_count = 1;
    }
#endif
#ifdef DSISSH_CONNECT_PREVIEW
    do {
        if (connect_saved(1) >= 0)
            return 0;
    } while (connection_retry());
    return 0;
#endif
#ifdef DSISSH_NET_PREVIEW
    network_scheduling_preview();
    return 0;
#endif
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
    screen("DSiSSH " DSISSH_BUILD "\r\nChecking launch mode...\r\n");
    status(NULL, "Checking DSi mode...");
    if (!isDSiMode()) {
        acknowledge_error(
            "DSi mode required.\r\n\r\nIn TWiLight Menu++, select this\r\napplication, "
            "press Y and choose\r\nDSi mode. Then launch again.\r\n");
        return 1;
    }
    if (!open_sd())
        return 1;
#ifdef DSISSH_DEV_AGENT
    return development_main();
#endif
    snprintf(hosts_path, sizeof hosts_path, "%s/known_hosts", data_dir);
    snprintf(profiles_path, sizeof profiles_path, "%s/profiles.tsv", data_dir);
    snprintf(ssh_dir, sizeof ssh_dir, "%s/ssh", data_dir);
    snprintf(config_path, sizeof config_path, "%s/ssh/config", data_dir);
    char user_path[128];
    snprintf(user_path, sizeof user_path, "%s/default-user", ssh_dir);
    FILE *user_file = fopen(user_path, "r");
    if (user_file) {
        if (fgets(config_user, sizeof config_user, user_file))
            config_user[strcspn(config_user, "\r\n")] = 0;
        fclose(user_file);
    }
    config_count = ssh_config_hosts(config_path, config_aliases, SSH_CONFIG_HOSTS);
    /* Wi-Fi must initialize before Mbed TLS requests entropy from Wifi_Random. */
    if (!wifi_start()) {
        if (wifi_init_done && wifi_init_ok) {
            Wifi_DisableWifi();
            cothread_yield_irq(IRQ_VBLANK);
            cothread_yield_irq(IRQ_VBLANK);
        }
        flush_trace_on_exit();
        return 1;
    }
    SshProfile profiles[8];
    int count = profiles_load(profiles_path, profiles, 8);
    for (;;) {
        int selected = choose_profile(profiles, count);
        if (selected < 0)
            break;
        if (selected >= count && selected < count + config_count) {
            connect_config(config_aliases[selected - count]);
            continue;
        }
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
            acknowledge_error("Invalid port.\r\nUse 1 through 65535.");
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
            acknowledge_error("Host and username are required.");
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
            acknowledge_error("Could not save connection profile.\r\nLogin can still continue.");
        queued = 0;
        SshHooks hooks = {tick, millis, status, trust, output, input, NULL, credential_prompt};
        char error[256];
        /* Trust dialog runs before terminal input becomes active. */
        int result = ssh_run(&profile, secret, hosts_path, &hooks, NULL, error, sizeof error);
        volatile char *wipe = secret;
        for (size_t i = 0; i < sizeof secret; i++)
            wipe[i] = 0;
        session_active = 0;
        queued = 0;
        if (result < 0)
            acknowledge_error(error);
        else
            acknowledge("Disconnected.\r\nA: choose another host");
    }
    Wifi_DisconnectAP();
    Wifi_DisableWifi();
    cothread_yield_irq(IRQ_VBLANK);
    cothread_yield_irq(IRQ_VBLANK);
    flush_trace_on_exit();
    return 0;
}

#ifdef DSISSH_DEV_AGENT
/* Dedicated build: never opens the user's profiles, keys, history or known_hosts. */
static uint32_t development_started;
static unsigned development_buttons, development_touches;
static int fixture_seen;
static char fixture_output[128];
static size_t fixture_used;
static int fixture_tick(void *ctx) {
    if (millis(NULL) - development_started > 15000)
        return -1;
    return tick(ctx);
}
static int fixture_trust(void *ctx, const char *host, const char *fingerprint) {
    (void)ctx;
    if (strcmp(host, "10.42.0.1"))
        return 0;
    FILE *file = fopen("sd:/DSiDev/work/fixtures/fingerprint.txt", "r");
    if (!file)
        return 0;
    char expected[128] = {0};
    int read = fgets(expected, sizeof expected, file) != NULL;
    fclose(file);
    expected[strcspn(expected, "\r\n")] = 0;
    return read && !strcmp(expected, fingerprint);
}
static void fixture_receive(void *ctx, const char *data, size_t count) {
    (void)ctx;
    if (count > sizeof fixture_output - 1 - fixture_used)
        count = sizeof fixture_output - 1 - fixture_used;
    memcpy(fixture_output + fixture_used, data, count);
    fixture_used += count;
    fixture_output[fixture_used] = 0;
    if (strstr(fixture_output, "DSiDev SSH fixture OK"))
        fixture_seen = 1;
    /* Only this controlled server's output is drawn. No commands are collected. */
    term_feed(&terminal, data, count);
}
static void fixture_status(void *ctx, const char *message) {
    (void)ctx;
    (void)message; /* Authentication diagnostics do not enter remote logs. */
}
static int fixture_input(void *ctx, char *data, size_t capacity) {
    (void)ctx;
    (void)data;
    (void)capacity;
    return 0;
}
static int development_capture(const char *directory) {
    draw();
    return ddev_nds_capture(directory);
}
static int development_test(const char *name, char *result, size_t capacity) {
    if (!strcmp(name, "input-check")) {
        unsigned buttons = button_events - development_buttons;
        unsigned touches = touch_events - development_touches;
        snprintf(result, capacity, "{\"buttons\":%u,\"touches\":%u}", buttons, touches);
        return buttons && touches ? 0 : EIO;
    }
    if (!strcmp(name, "smoke")) {
        development_buttons = button_events;
        development_touches = touch_events;
        screen("DSiDev controlled terminal test\r\n");
        text("\033[31mRed\033[0m normal\r\n");
        for (int i = 0; i < 32; ++i) {
            char line[32];
            snprintf(line, sizeof line, "Fixture row %02d\r\n", i);
            text(line);
        }
        draw();
        if (terminal.history_count < 1)
            return EIO;
        snprintf(result, capacity, "{\"test\":\"smoke\",\"terminal\":true,\"history\":%d}",
                 terminal.history_count);
        return 0;
    }
    if (!strcmp(name, "ssh")) {
        SshProfile profile = {.host = "10.42.0.1", .user = "dsidev", .port = 2224};
        SshHooks hooks = {fixture_tick,    millis,        fixture_status, fixture_trust,
                          fixture_receive, fixture_input, NULL,           NULL};
        fixture_seen = 0;
        fixture_used = 0;
        fixture_output[0] = 0;
        development_started = millis(NULL);
        char error[256];
        int rc = ssh_run(&profile, "dsidev-fixture-only", "sd:/DSiDev/work/fixtures/known_hosts",
                         &hooks, NULL, error, sizeof error);
        memset(fixture_output, 0, sizeof fixture_output);
        snprintf(result, capacity, "{\"test\":\"ssh\",\"marker\":%s}",
                 fixture_seen ? "true" : "false");
        return rc >= 0 && fixture_seen ? 0 : EIO;
    }
    return ENOENT;
}
static int development_main(void) {
    screen("DSiDev development edition\r\n");
    if (!Wifi_InitDefault(INIT_ONLY | WIFI_ATTEMPT_DSI_MODE))
        return 1;
    DdevHooks hooks = {ddev_nds_launch, development_test, development_capture, NULL};
    int dev_error = ddev_nds_init("DSiSSH", DSISSH_DEV_REVISION, &hooks);
    if (dev_error) {
        char message[256];
        snprintf(message, sizeof message, "DSiDev: %s\r\nError %d: %s", ddev_nds_startup_stage(),
                 dev_error, strerror(dev_error));
        acknowledge_error(message);
        return 1;
    }
    text("Waiting for laptop.\r\nL+R+SELECT: stop agent.\r\n");
    session_active = 1;
    while (ddev_nds_enabled()) {
        tick(NULL);
        if ((raw_buttons & (KEY_L | KEY_R | KEY_SELECT)) == (KEY_L | KEY_R | KEY_SELECT))
            ddev_nds_stop();
        /* Test inputs exercise the real input path; no ordinary SSH session exists here. */
        char discarded[512];
        input(NULL, discarded, sizeof discarded);
    }
    Wifi_DisconnectAP();
    Wifi_DisableWifi();
    return 0;
}
#endif
