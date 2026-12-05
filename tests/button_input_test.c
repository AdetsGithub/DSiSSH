#include "button_input.h"
#include <assert.h>
#include <stdio.h>

enum { UP = 1u << 6, DOWN = 1u << 7, L = 1u << 9 };

int main(void) {
    ButtonInput input = {0};
    unsigned pressed;
    assert(button_input_poll(&input, 0, &pressed) == 0 && !pressed);
    assert(button_input_poll(&input, L, &pressed) == L && pressed == L);
    assert(button_input_poll(&input, L | UP, &pressed) == UP && pressed == UP);
    for (int i = 1; i < BUTTON_INPUT_DELAY; i++)
        assert(button_input_poll(&input, L | UP, &pressed) == 0 && !pressed);
    assert(button_input_poll(&input, L | UP, &pressed) == (L | UP) && !pressed);
    for (int i = 1; i < BUTTON_INPUT_REPEAT; i++)
        assert(button_input_poll(&input, L | UP, &pressed) == 0 && !pressed);
    assert(button_input_poll(&input, L | UP, &pressed) == (L | UP) && !pressed);
    assert(button_input_poll(&input, L, &pressed) == 0 && !pressed);
    assert(button_input_poll(&input, L | DOWN, &pressed) == DOWN && pressed == DOWN);
    assert(button_input_poll(&input, 0, &pressed) == 0 && !pressed);
    for (int i = 0; i < 60; i++)
        assert(button_input_poll(&input, 0, &pressed) == 0 && !pressed);
    /* Arrow-first chords expose the L press and both held bits to the UI. */
    assert(button_input_poll(&input, UP, &pressed) == UP && pressed == UP);
    assert(button_input_poll(&input, L | UP, &pressed) == L && pressed == L);
    assert(input.previous == (L | UP));
    /* Extended buttons continue to use SDK input, never this repeat state. */
    assert(button_input_poll(&input, 1u << 12, &pressed) == 0 && !pressed);
    puts("button input: physical presses, chords, repeat and release passed");
    return 0;
}
