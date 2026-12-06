#include "touch_keyboard.h"
#include <string.h>

/* Palette entries 16..21 are independent of the status console palette. */
enum { SHIFT = 256, SYMBOLS, CTRL, ALT };
static const char letters[3][11] = {"qwertyuiop", "asdfghjkl\b", "^zxcvbnm./"};
static const char symbols[3][11] = {"1234567890", "`~\\|:;\"'?\b", "^[]{}<>-_="};
static const char shifted_symbols[3][11] = {"!@#$%^&*()", "+,./!?$%&\b", "^()<>\\|:;="};
static int key_at(int x, int y) {
    if (x < 0 || x >= 256 || y < 32 || y >= 192)
        return -1;
    int row = (y - 32) / 40;
    if (row < 3)
        return row * 10 + x * 10 / 256;
    if (x < 32) return 30;
    if (x < 64) return 31;
    if (x < 104) return 32;
    if (x < 192) return 33;
    return 34;
}
static int key_value(TouchKeyboard *k, int key) {
    if (key == 20) return SHIFT;
    if (key == 30) return CTRL;
    if (key == 31) return ALT;
    if (key == 32) return SYMBOLS;
    if (key == 33) return ' ';
    if (key == 34) return '\n';
    int c = (k->symbols ? symbols : letters)[key / 10][key % 10];
    if (k->shift) {
        if (!k->symbols && c >= 'a' && c <= 'z') c -= 32;
        else if (!k->symbols && c == '.') c = ',';
        else if (!k->symbols && c == '/') c = '?';
        else if (k->symbols) {
            c = shifted_symbols[key / 10][key % 10];
        }
    }
    return c;
}
/* DS VRAM accepts halfword writes, including for an 8-bit bitmap. */
static void pixel(TouchKeyboard *k, int x, int y, unsigned color) {
    unsigned offset = y * 128 + x / 2, shift = (x & 1) * 8;
    k->pixels[offset] = (k->pixels[offset] & ~(255u << shift)) | (color << shift);
}
static void render(TouchKeyboard *k) {
    for (int key = 0; key < 35; key++) {
        int row = key < 30 ? key / 10 : 3;
        int x0, x1;
        if (row < 3) {
            /* Match integer hit-test boundaries exactly. */
            x0 = ((key % 10) * 256 + 9) / 10;
            x1 = (((key % 10) + 1) * 256 + 9) / 10;
        } else {
            static const int edges[] = {0, 32, 64, 104, 192, 256};
            x0 = edges[key - 30]; x1 = edges[key - 29];
        }
        int y0 = 32 + row * 40, c = key_value(k, key);
        int selected = (c == SHIFT && k->shift) || (c == SYMBOLS && k->symbols) ||
                       (c == CTRL && k->ctrlPressed) || (c == ALT && k->altPressed);
        int bg = key == k->active ? 20 : selected ? 19 : c >= 256 || c < 32 ? 18 : 17;
        for (int y = y0; y < y0 + 40; y++)
            for (int x = x0; x < x1; x++)
                pixel(k, x, y, y == y0 || y == y0 + 39 || x == x0 || x == x1 - 1 ? 16 : bg);
        char label[2] = {(char)c, 0};
        const char *s = c == SHIFT ? "Sft" : c == SYMBOLS ? (k->symbols ? "ABC" : "123") :
                        c == CTRL ? "Ctl" : c == ALT ? "Alt" : c == '\b' ? "Bsp" :
                        c == '\n' ? "Enter" : c == ' ' ? "Space" : label;
        int left = x0 + (x1 - x0 - (int)strlen(s) * 8) / 2;
        for (int i = 0; s[i]; i++)
            for (int y = 0; y < 8; y++)
                for (int x = 0; x < 8; x++)
                    if (k->font[(unsigned char)s[i]][y] & (1 << (7 - x)))
                        pixel(k, left + i * 8 + x, y0 + 16 + y, selected || key == k->active ? 16 : 21);
    }
}
void touch_keyboard_init(TouchKeyboard *k, uint16_t *pixels, const uint8_t font[256][8]) {
    memset(k, 0, sizeof *k);
    k->pixels = pixels; k->font = font; k->active = -1;
    render(k);
}
int touch_keyboard_update(TouchKeyboard *k, int down, int held, int x, int y) {
    int changed = 0;
    if (k->release_modifiers) {
        k->shift = k->ctrlPressed = k->altPressed = k->release_modifiers = 0;
        changed = 1;
    }
    int key = held ? key_at(x, y) : -1;
    /* Sliding off cancels repeat; sliding onto another key needs a new tap. */
    if (key != k->active && !down) key = -1;
    if (key != k->active) { k->active = key; k->frames = 0; changed = 1; }
    int c = key >= 0 ? key_value(k, key) : 0;
    int fire = down && key >= 0;
    if (key >= 0 && ++k->frames > 30 && c == '\b' && k->frames % 5 == 0) fire = 1;
    if (fire) {
        if (c == SHIFT) k->shift = !k->shift;
        else if (c == SYMBOLS) { k->symbols = !k->symbols; k->shift = 0; }
        else if (c == CTRL) k->ctrlPressed = !k->ctrlPressed;
        else if (c == ALT) k->altPressed = !k->altPressed;
        else k->release_modifiers = 1;
        changed = 1;
    }
    if (changed) render(k);
    return fire && c < 256 ? c : 0;
}
