#include "button_input.h"

unsigned button_input_poll(ButtonInput *input, unsigned held, unsigned *pressed) {
    held &= BUTTON_INPUT_MASK;
    *pressed = held & ~input->previous;
    if (held != input->previous) {
        input->previous = held;
        input->countdown = BUTTON_INPUT_DELAY;
        return *pressed;
    }
    if (held && --input->countdown <= 0) {
        input->countdown = BUTTON_INPUT_REPEAT;
        return held;
    }
    return 0;
}

void button_input_sample(ButtonBuffer *buffer, unsigned held) {
    unsigned pressed;
    held &= BUTTON_INPUT_MASK;
    unsigned keys = button_input_poll(&buffer->input, held, &pressed);
    buffer->held = held;
    /* Holding the scroll modifier alone has no repeat action. Do not let
     * those idle repeats queue ahead of the next arrow or exit button. */
    if (!keys || (keys == BUTTON_INPUT_L && !pressed))
        return;
    if (!pressed && buffer->count) {
        unsigned last = (buffer->next + buffer->count - 1) % BUTTON_INPUT_EVENTS;
        if (!buffer->events[last].pressed && buffer->events[last].held == held &&
            buffer->events[last].keys == keys)
            return; /* A delayed UI needs one pending repeat, not a backlog. */
    }
    if (buffer->count == BUTTON_INPUT_EVENTS) {
        /* Keep recent input if a long blocking operation fills the queue. */
        buffer->next = (buffer->next + 1) % BUTTON_INPUT_EVENTS;
        buffer->count--;
    }
    unsigned index = (buffer->next + buffer->count) % BUTTON_INPUT_EVENTS;
    buffer->events[index] = (ButtonEvent){held, pressed, keys};
    buffer->count++;
}

void button_input_refresh(ButtonBuffer *buffer, unsigned held) {
    held &= BUTTON_INPUT_MASK;
    /* Reconcile live transitions even if another SDK component has replaced
     * the VBlank callback. Unchanged reads must not advance repeat timing. */
    if (held != buffer->held)
        button_input_sample(buffer, held);
}

ButtonEvent button_input_take(ButtonBuffer *buffer) {
    if (!buffer->count)
        return (ButtonEvent){buffer->held, 0, 0};
    ButtonEvent event = buffer->events[buffer->next];
    buffer->next = (buffer->next + 1) % BUTTON_INPUT_EVENTS;
    buffer->count--;
    return event;
}
