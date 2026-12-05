#ifndef DSISSH_TERMINAL_H
#define DSISSH_TERMINAL_H
#include <stddef.h>
#include <stdint.h>
#define TERM_COLS 32
#define TERM_ROWS 24
#define TERM_HISTORY 256
typedef struct {
    uint8_t ch, fg, bg;
} Cell;
typedef struct {
    Cell screen[TERM_ROWS][TERM_COLS], alternate[TERM_ROWS][TERM_COLS];
    Cell history[TERM_HISTORY][TERM_COLS];
    int x, y, sx, sy, top, bottom, fg, bg, bold, inverse, wrap, pending_wrap;
    int alt, cursor, app_cursor, history_count, history_next, view;
    int state, params[16], argc, priv, intermediate, utf_left, utf_code, osc_escape;
    int main_x, main_y, dirty;
    int g0, g1, charset, designate, origin;
    unsigned mouse_modes;
    int mouse_sgr;
    char reply[64];
    size_t reply_len;
} Terminal;
void term_init(Terminal *t);
void term_feed(Terminal *t, const char *s, size_t n);
void term_scroll_view(Terminal *t, int delta);
size_t term_scroll_input(Terminal *t, int delta, char *out, size_t size);
const Cell *term_row(const Terminal *t, int row);
#endif
