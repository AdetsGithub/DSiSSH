#ifndef TOUCH_KEYBOARD_H
#define TOUCH_KEYBOARD_H
#include <stdint.h>

/* Four 40-pixel rows, leaving a 32-pixel status strip. */
typedef struct {
    int shift, symbols, ctrlPressed, altPressed;
    int release_modifiers, active, frames;
    uint16_t *pixels;
    const uint8_t (*font)[8];
} TouchKeyboard;
void touch_keyboard_init(TouchKeyboard *keyboard, uint16_t *pixels, const uint8_t font[256][8]);
int touch_keyboard_update(TouchKeyboard *keyboard, int down, int held, int x, int y);
#endif
