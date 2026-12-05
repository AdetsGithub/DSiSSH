#include "terminal.h"
#include <stdio.h>
#include <string.h>
static int clamp(int v, int a, int b) {
    return v < a ? a : v > b ? b : v;
}
static Cell blank(Terminal *t) {
    return (Cell){' ', (uint8_t)t->fg, (uint8_t)t->bg};
}
static void clear_cells(Terminal *t, Cell *p, int n) {
    while (n-- > 0)
        *p++ = blank(t);
    t->dirty = 1;
}
static void scroll(Terminal *t, int down) {
    int a = t->top, b = t->bottom;
    if (!down) {
        /* A shorter region may reserve footer rows. Output leaving the top
         * of the main screen still belongs in local scrollback. */
        if (!t->alt && a == 0) {
            memcpy(t->history[t->history_next], t->screen[0], sizeof t->screen[0]);
            t->history_next = (t->history_next + 1) % TERM_HISTORY;
            if (t->history_count < TERM_HISTORY)
                t->history_count++;
            if (t->view && t->view < t->history_count)
                t->view++;
        }
        memmove(t->screen[a], t->screen[a + 1], (size_t)(b - a) * sizeof t->screen[0]);
        clear_cells(t, t->screen[b], TERM_COLS);
    } else {
        memmove(t->screen[a + 1], t->screen[a], (size_t)(b - a) * sizeof t->screen[0]);
        clear_cells(t, t->screen[a], TERM_COLS);
    }
    t->dirty = 1;
}
static void newline(Terminal *t) {
    t->pending_wrap = 0;
    if (t->y == t->bottom)
        scroll(t, 0);
    else if (t->y < TERM_ROWS - 1)
        t->y++;
}
void term_init(Terminal *t) {
    memset(t, 0, sizeof *t);
    t->fg = 7;
    t->bottom = TERM_ROWS - 1;
    t->cursor = t->wrap = 1;
    clear_cells(t, &t->screen[0][0], TERM_ROWS * TERM_COLS);
}
static int p(Terminal *t, int i, int def) {
    return i >= t->argc || t->params[i] == 0 ? def : t->params[i];
}
static int palette(int n) { /* Collapse xterm's palette to the DS 16 colours. */
    if (n < 16)
        return n;
    if (n >= 232)
        return n >= 244 ? 7 : 8;
    n -= 16;
    int r = n / 36, g = (n / 6) % 6, b = n % 6;
    return (r >= 3 ? 1 : 0) | (g >= 3 ? 2 : 0) | (b >= 3 ? 4 : 0) | ((r + g + b) >= 12 ? 8 : 0);
}
static void csi(Terminal *t, char cmd) {
    /* Prefixes and intermediate bytes are part of the command identity.
     * In particular CSI ? u, > n u and < u are keyboard-protocol controls,
     * not the unprefixed CSI u cursor restore. Ignore unsupported controls
     * without changing cursor/buffers or advertising keyboard extensions. */
    if (t->intermediate)
        return;
    if (t->priv &&
        !(t->priv == '?' && (cmd == 'h' || cmd == 'l' || cmd == 'J' || cmd == 'K' || cmd == 'n')))
        return;
    int n = p(t, 0, 1), x = t->x, y = t->y;
    switch (cmd) {
    case 'A':
        t->y = clamp(y - n, 0, TERM_ROWS - 1);
        break;
    case 'B':
    case 'e':
        t->y = clamp(y + n, 0, TERM_ROWS - 1);
        break;
    case 'C':
    case 'a':
        t->x = clamp(x + n, 0, TERM_COLS - 1);
        break;
    case 'D':
        t->x = clamp(x - n, 0, TERM_COLS - 1);
        break;
    case 'E':
        t->y = clamp(y + n, 0, TERM_ROWS - 1);
        t->x = 0;
        break;
    case 'F':
        t->y = clamp(y - n, 0, TERM_ROWS - 1);
        t->x = 0;
        break;
    case 'G':
    case '`':
        t->x = clamp(n - 1, 0, TERM_COLS - 1);
        break;
    case 'd':
        t->y = clamp(n - 1 + (t->origin ? t->top : 0), t->origin ? t->top : 0,
                     t->origin ? t->bottom : TERM_ROWS - 1);
        break;
    case 'H':
    case 'f':
        t->y = clamp(n - 1 + (t->origin ? t->top : 0), t->origin ? t->top : 0,
                     t->origin ? t->bottom : TERM_ROWS - 1);
        t->x = clamp(p(t, 1, 1) - 1, 0, TERM_COLS - 1);
        break;
    case 'J':
        n = t->params[0];
        if (n == 2 || n == 3)
            clear_cells(t, &t->screen[0][0], TERM_ROWS * TERM_COLS);
        else if (n == 0) {
            clear_cells(t, &t->screen[y][x], TERM_COLS - x);
            for (int r = y + 1; r < TERM_ROWS; r++)
                clear_cells(t, t->screen[r], TERM_COLS);
        } else if (n == 1) {
            for (int r = 0; r < y; r++)
                clear_cells(t, t->screen[r], TERM_COLS);
            clear_cells(t, t->screen[y], x + 1);
        }
        if (n == 3)
            t->history_count = t->history_next = t->view = 0;
        break;
    case 'K':
        n = t->params[0];
        if (n == 0)
            clear_cells(t, &t->screen[y][x], TERM_COLS - x);
        else if (n == 1)
            clear_cells(t, t->screen[y], x + 1);
        else if (n == 2)
            clear_cells(t, t->screen[y], TERM_COLS);
        break;
    case 'X':
        clear_cells(t, &t->screen[y][x], clamp(n, 0, TERM_COLS - x));
        break;
    case 'P':
        n = clamp(n, 1, TERM_COLS - x);
        memmove(&t->screen[y][x], &t->screen[y][x + n], (size_t)(TERM_COLS - x - n) * sizeof(Cell));
        clear_cells(t, &t->screen[y][TERM_COLS - n], n);
        break;
    case '@':
        n = clamp(n, 1, TERM_COLS - x);
        memmove(&t->screen[y][x + n], &t->screen[y][x], (size_t)(TERM_COLS - x - n) * sizeof(Cell));
        clear_cells(t, &t->screen[y][x], n);
        break;
    case 'L':
    case 'M':
        if (y >= t->top && y <= t->bottom) {
            int old = t->top;
            t->top = y;
            for (int i = 0; i < clamp(n, 1, TERM_ROWS); i++)
                scroll(t, cmd == 'L');
            t->top = old;
        }
        break;
    case 'S':
    case 'T':
        for (int i = 0; i < clamp(n, 1, TERM_ROWS); i++)
            scroll(t, cmd == 'T');
        break;
    case 'r': {
        int a = n - 1, b = p(t, 1, TERM_ROWS) - 1;
        if (a >= 0 && b < TERM_ROWS && a < b) {
            t->top = a;
            t->bottom = b;
            t->x = t->y = 0;
        }
        break;
    }
    case 'n':
        if (n == 6)
            t->reply_len =
                (size_t)snprintf(t->reply, sizeof t->reply, "\033[%d;%dR", t->y + 1, t->x + 1);
        else if (n == 5) {
            strcpy(t->reply, "\033[0n");
            t->reply_len = 4;
        }
        break;
    case 'c':
        strcpy(t->reply, "\033[?1;2c");
        t->reply_len = 7;
        break;
    case 's':
        t->sx = x;
        t->sy = y;
        break;
    case 'u':
        t->x = t->sx;
        t->y = t->sy;
        break;
    case 'm':
        for (int i = 0; i < t->argc; i++) {
            n = t->params[i];
            if (n == 0) {
                t->fg = 7;
                t->bg = t->bold = t->inverse = 0;
            } else if (n == 1)
                t->bold = 1;
            else if (n == 22)
                t->bold = 0;
            else if (n == 7)
                t->inverse = 1;
            else if (n == 27)
                t->inverse = 0;
            else if (n >= 30 && n <= 37)
                t->fg = n - 30;
            else if (n >= 40 && n <= 47)
                t->bg = n - 40;
            else if (n >= 90 && n <= 97)
                t->fg = n - 90 + 8;
            else if (n >= 100 && n <= 107)
                t->bg = n - 100 + 8;
            else if (n == 39)
                t->fg = 7;
            else if (n == 49)
                t->bg = 0;
            else if ((n == 38 || n == 48) && i + 2 < t->argc && t->params[i + 1] == 5) {
                int c = palette(clamp(t->params[i + 2], 0, 255));
                if (n == 38)
                    t->fg = c;
                else
                    t->bg = c;
                i += 2;
            } else if ((n == 38 || n == 48) && i + 4 < t->argc && t->params[i + 1] == 2) {
                int r = t->params[i + 2], g = t->params[i + 3], b = t->params[i + 4];
                int c = (r > 127 ? 1 : 0) | (g > 127 ? 2 : 0) | (b > 127 ? 4 : 0) |
                        ((r + g + b) > 600 ? 8 : 0);
                if (n == 38)
                    t->fg = c;
                else
                    t->bg = c;
                i += 4;
            }
        }
        break;
    case 'h':
    case 'l':
        if (t->priv == '?')
            for (int i = 0; i < t->argc; i++) {
                n = t->params[i];
                int on = cmd == 'h';
                if (n == 1)
                    t->app_cursor = on;
                if (n == 7)
                    t->wrap = on;
                if (n == 6) {
                    t->origin = on;
                    t->x = 0;
                    t->y = on ? t->top : 0;
                }
                if (n == 25)
                    t->cursor = on;
                /* Full-screen apps own their transcript and request wheel
                 * events rather than terminal-local history navigation. */
                if (n == 1000 || n == 1002 || n == 1003) {
                    unsigned bit = 1u << (n - 1000);
                    if (on)
                        t->mouse_modes |= bit;
                    else
                        t->mouse_modes &= ~bit;
                }
                if (n == 1006)
                    t->mouse_sgr = on;
                if (n == 1049 || n == 47 || n == 1047) {
                    if (on && !t->alt) {
                        memcpy(t->alternate, t->screen, sizeof t->screen);
                        t->main_x = t->x;
                        t->main_y = t->y;
                        clear_cells(t, &t->screen[0][0], TERM_ROWS * TERM_COLS);
                        t->x = t->y = 0;
                        t->alt = 1;
                        t->view = 0;
                    } else if (!on && t->alt) {
                        memcpy(t->screen, t->alternate, sizeof t->screen);
                        t->x = t->main_x;
                        t->y = t->main_y;
                        t->alt = 0;
                        t->view = 0;
                    }
                }
            }
        break;
    }
    t->pending_wrap = 0;
    t->dirty = 1;
}
static void put(Terminal *t, unsigned char c) {
    if ((t->charset ? t->g1 : t->g0)) {
        if (c == 'q')
            c = '-';
        else if (c == 'x')
            c = '|';
        else if (strchr("ljkmntuvw", c))
            c = '+';
    }
    if (t->pending_wrap && t->wrap) {
        t->x = 0;
        newline(t);
    }
    t->pending_wrap = 0;
    int fg = t->fg | (t->bold ? 8 : 0), bg = t->bg;
    t->screen[t->y][t->x] =
        (Cell){c, (uint8_t)(t->inverse ? bg : fg), (uint8_t)(t->inverse ? fg : bg)};
    if (t->x < TERM_COLS - 1)
        t->x++;
    else
        t->pending_wrap = 1;
    t->dirty = 1;
}
void term_feed(Terminal *t, const char *s, size_t len) {
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (t->state == 3) {
            if (c == 7 || (t->osc_escape && c == '\\'))
                t->state = 0;
            t->osc_escape = c == 27;
            continue;
        }
        if (t->state == 4) {
            if (t->designate)
                t->g1 = c == '0';
            else
                t->g0 = c == '0';
            t->state = 0;
            continue;
        }
        if (c == 27) {
            t->state = 1;
            t->utf_left = 0;
            continue;
        }
        if (t->state == 1) {
            t->state = 0;
            if (c == '[') {
                t->state = 2;
                t->argc = 1;
                t->priv = 0;
                t->intermediate = 0;
                memset(t->params, 0, sizeof t->params);
            } else if (c == ']' || c == 'P' || c == '^' || c == '_') {
                t->state = 3;
                t->osc_escape = 0;
            } else if (c == '(' || c == ')') {
                t->state = 4;
                t->designate = c == ')';
            } else if (c == '7') {
                t->sx = t->x;
                t->sy = t->y;
            } else if (c == '8') {
                t->x = t->sx;
                t->y = t->sy;
            } else if (c == 'D')
                newline(t);
            else if (c == 'E') {
                t->x = 0;
                newline(t);
            } else if (c == 'M') {
                if (t->y == t->top)
                    scroll(t, 1);
                else if (t->y)
                    t->y--;
            } else if (c == 'c')
                term_init(t);
            continue;
        }
        if (t->state == 2) {
            if (c >= 0x3c && c <= 0x3f)
                t->priv = c;
            else if (c >= 0x20 && c <= 0x2f)
                t->intermediate = 1;
            else if (c >= '0' && c <= '9') {
                int *j = &t->params[t->argc - 1];
                *j = clamp(*j * 10 + c - '0', 0, 9999);
            } else if (c == ';') {
                if (t->argc < 16)
                    t->argc++;
            } else if (c >= 0x40 && c <= 0x7e) {
                csi(t, (char)c);
                t->state = 0;
            }
            continue;
        }
        if (c == 14) {
            t->charset = 1;
            continue;
        } else if (c == 15) {
            t->charset = 0;
            continue;
        } else if (c == '\r') {
            t->x = 0;
            t->pending_wrap = 0;
        } else if (c == '\n')
            newline(t);
        else if (c == '\b') {
            if (t->x)
                t->x--;
            t->pending_wrap = 0;
        } else if (c == '\t') {
            int stop = (t->x / 8 + 1) * 8;
            t->x = clamp(stop, 0, TERM_COLS - 1);
            t->pending_wrap = 0;
        } else if (c < 32 || c == 127)
            continue;
        else if (t->utf_left) {
            if ((c & 0xc0) == 0x80) {
                t->utf_code = (t->utf_code << 6) | (c & 63);
                if (--t->utf_left == 0) {
                    int u = t->utf_code;
                    put(t, u >= 0x2500 && u <= 0x257f ? (u == 0x2500   ? '-'
                                                         : u == 0x2502 ? '|'
                                                                       : '+')
                                                      : '?');
                }
            } else {
                t->utf_left = 0;
                put(t, '?');
            }
        } else if (c >= 0xc2 && c <= 0xf4) {
            t->utf_left = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
            t->utf_code = c & ((1 << (6 - t->utf_left)) - 1);
        } else if (c < 128)
            put(t, c);
        t->dirty = 1;
    }
}
void term_scroll_view(Terminal *t, int delta) {
    t->view = clamp(t->view + delta, 0, t->history_count);
    t->dirty = 1;
}
size_t term_scroll_input(Terminal *t, int delta, char *out, size_t size) {
    if (!t->mouse_modes) {
        term_scroll_view(t, delta);
        return 0;
    }
    /* Report the wheel over the transcript, away from a bottom composer.
     * Wheel events have no matching button-release report. */
    char event[32];
    int column = TERM_COLS / 2, row = TERM_ROWS / 3;
    if (t->mouse_sgr)
        snprintf(event, sizeof event, "\033[<%d;%d;%dM", delta > 0 ? 64 : 65, column, row);
    else
        snprintf(event, sizeof event, "\033[M%c%c%c", delta > 0 ? 96 : 97,
                 column + 32, row + 32);
    size_t length = strlen(event), used = 0;
    int steps = clamp(delta, -TERM_ROWS, TERM_ROWS);
    if (steps < 0)
        steps = -steps;
    for (int i = 0; i < steps && length <= size - used; i++) {
        memcpy(out + used, event, length);
        used += length;
    }
    if (used) {
        t->view = 0;
        t->dirty = 1;
    }
    return used;
}
const Cell *term_row(const Terminal *t, int row) {
    int r = row - t->view;
    if (r >= 0)
        /* While browsing history in an alternate-screen app, show the
         * saved main screen below its history, preserving the live app. */
        return t->alt && t->view ? t->alternate[r] : t->screen[r];
    int h = (t->history_next + r + TERM_HISTORY) % TERM_HISTORY;
    return t->history[h];
}
