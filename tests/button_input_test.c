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
    /* Busy SSH/rendering code can miss an entire chord between UI ticks.
     * VBlank captures it with the L state from the time of the arrow press. */
    ButtonBuffer buffer = {0};
    button_input_sample(&buffer, L);
    button_input_sample(&buffer, L | UP);
    button_input_sample(&buffer, 0);
    ButtonEvent event = button_input_take(&buffer);
    assert(event.held == L && event.pressed == L && event.keys == L);
    event = button_input_take(&buffer);
    assert(event.held == (L | UP) && event.pressed == UP && event.keys == UP);
    event = button_input_take(&buffer);
    assert(!event.held && !event.pressed && !event.keys);
    /* Repeat timing depends on VBlanks, not how often the SSH loop runs. */
    button_input_sample(&buffer, L | DOWN);
    for (int i = 0; i < BUTTON_INPUT_DELAY; i++)
        button_input_sample(&buffer, L | DOWN);
    for (int i = 0; i < 120; i++)
        button_input_sample(&buffer, L | DOWN);
    assert(buffer.count == 2);
    button_input_sample(&buffer, 0);
    event = button_input_take(&buffer);
    assert(event.keys == (L | DOWN) && event.pressed == (L | DOWN));
    event = button_input_take(&buffer);
    assert(event.keys == (L | DOWN) && !event.pressed && event.held == (L | DOWN));
    /* Overflow stays bounded and retains the most recent press. */
    for (int i = 0; i < BUTTON_INPUT_EVENTS + 4; i++) {
        button_input_sample(&buffer, UP);
        button_input_sample(&buffer, 0);
    }
    assert(buffer.count == BUTTON_INPUT_EVENTS);
    for (int i = 0; i < BUTTON_INPUT_EVENTS; i++) {
        event = button_input_take(&buffer);
        assert(event.keys == UP && event.held == UP && event.pressed == UP);
    }
    assert(!buffer.count && !button_input_take(&buffer).keys);
    button_input_sample(&buffer, L);
    for (int i = 0; i < 120; i++)
        button_input_sample(&buffer, L);
    assert(buffer.count == 1); /* No backlog from holding L alone. */
    /* A missed interrupt must not leave the live indicator stuck on L.
     * Historical modifier bits remain attached only to their own events. */
    button_input_refresh(&buffer, 0);
    assert(buffer.held == 0);
    event = button_input_take(&buffer);
    assert(event.held == L && event.pressed == L);
    event = button_input_take(&buffer);
    assert(!event.held && !event.keys && !event.pressed);
    /* Fresh press/release transitions still work without interrupt samples. */
    button_input_refresh(&buffer, UP);
    for (int i = 0; i < 120; i++)
        button_input_refresh(&buffer, UP);
    assert(buffer.count == 1);
    button_input_refresh(&buffer, 0);
    event = button_input_take(&buffer);
    assert(event.held == UP && event.keys == UP && event.pressed == UP);
    assert(!buffer.held && !button_input_take(&buffer).held);
    puts("button input: physical presses, chords, repeat and release passed");
    return 0;
}
