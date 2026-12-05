#ifndef DSISSH_BUTTON_INPUT_H
#define DSISSH_BUTTON_INPUT_H

/* ARM9 hardware buttons, independent of ARM7/FIFO and SDK repeat latches. */
#define BUTTON_INPUT_MASK 0x3ffu
#define BUTTON_INPUT_DELAY 25
#define BUTTON_INPUT_REPEAT 5
#define BUTTON_INPUT_L (1u << 9)

typedef struct {
    unsigned previous;
    int countdown;
} ButtonInput;

unsigned button_input_poll(ButtonInput *input, unsigned held, unsigned *pressed);

#define BUTTON_INPUT_EVENTS 32
typedef struct {
    unsigned held, pressed, keys;
} ButtonEvent;
typedef struct {
    ButtonInput input;
    volatile ButtonEvent events[BUTTON_INPUT_EVENTS];
    volatile unsigned held, next, count;
} ButtonBuffer;

/* Sample from VBlank; refresh/take under a critical section in the UI thread. Each
 * event keeps its modifier state even if the buttons are released meanwhile. */
void button_input_sample(ButtonBuffer *buffer, unsigned held);
void button_input_refresh(ButtonBuffer *buffer, unsigned held);
ButtonEvent button_input_take(ButtonBuffer *buffer);
#endif
