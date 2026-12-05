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
