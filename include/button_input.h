#ifndef DSISSH_BUTTON_INPUT_H
#define DSISSH_BUTTON_INPUT_H

/* ARM9 hardware buttons, independent of ARM7/FIFO and SDK repeat latches. */
#define BUTTON_INPUT_MASK 0x3ffu
#define BUTTON_INPUT_DELAY 25
#define BUTTON_INPUT_REPEAT 5

typedef struct {
    unsigned previous;
    int countdown;
} ButtonInput;

unsigned button_input_poll(ButtonInput *input, unsigned held, unsigned *pressed);
#endif
