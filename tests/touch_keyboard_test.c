#include "touch_keyboard.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint16_t pixels[256 * 256 / 2];
static uint8_t font[256][8];
static TouchKeyboard keyboard;
static void release(void) { touch_keyboard_update(&keyboard, 0, 0, 0, 0); }
static int tap(int x, int y) {
    release();
    return touch_keyboard_update(&keyboard, 1, 1, x, y);
}
int main(void) {
    touch_keyboard_init(&keyboard, pixels, font);
    assert(tap(12, 52) == 'q');
    assert(tap(12, 132) == 0); /* Shift */
    assert(tap(12, 52) == 'Q');
    assert(tap(12, 52) == 'q');
    assert(tap(16, 172) == 0); /* Ctrl survives release until the next character. */
    release();
    assert(keyboard.ctrlPressed);
    assert(tap(64, 132) == 'x' && keyboard.ctrlPressed);
    release();
    assert(!keyboard.ctrlPressed);
    assert(tap(80, 172) == 0); /* Symbols */
    assert(tap(12, 52) == '1');
    assert(tap(12, 132) == 0); /* Shift symbols */
    assert(tap(12, 52) == '!');
    assert(tap(12, 52) == '1');
    assert(tap(240, 100) == '\b');
    int repeats = 0;
    for (int i = 0; i < 60; i++)
        repeats += touch_keyboard_update(&keyboard, 0, 1, 240, 100) == '\b';
    assert(repeats > 0);
    /* Leaving the key stops repeat, and sliding back cannot type accidentally. */
    assert(touch_keyboard_update(&keyboard, 0, 1, 240, 20) == 0);
    for (int i = 0; i < 60; i++)
        assert(touch_keyboard_update(&keyboard, 0, 1, 240, 100) == 0);
    assert(tap(160, 172) == ' ');
    assert(tap(224, 172) == '\n');
    /* Every printable ASCII character remains available in the two layers. */
    int available[128] = {0};
    for (int layer = 0; layer < 2; layer++)
        for (int shift = 0; shift < 2; shift++)
            for (int row = 0; row < 3; row++)
                for (int col = 0; col < 10; col++) {
                    release();
                    keyboard.symbols = layer; keyboard.shift = shift;
                    int c = touch_keyboard_update(&keyboard, 1, 1, col * 256 / 10 + 12,
                                                  32 + row * 40 + 20);
                    if (c > 0 && c < 128) available[c] = 1;
                }
    available[' '] = 1;
    for (int c = 32; c < 127; c++) assert(available[c]);
    /* Drawing never touches the header or the console map in the off-screen tail. */
    for (int i = 0; i < 32 * 128; i++) assert(pixels[i] == 0);
    for (int i = 192 * 128; i < 256 * 128; i++) assert(pixels[i] == 0);
    puts("touch keyboard tests passed");
}
