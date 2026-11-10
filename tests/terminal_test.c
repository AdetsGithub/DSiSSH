#include "terminal.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static Terminal t;
static void feed(const char *s) {
    term_feed(&t, s, strlen(s));
}
int main(void) {
    term_init(&t);
    feed("hello\r\nworld");
    assert(t.screen[1][0].ch == 'w');
    feed("\033[1;1H\033[31mX");
    assert(t.screen[0][0].ch == 'X' && t.screen[0][0].fg == 1);
    feed("\033[1049h"); /* non-private sequence must not switch */
    assert(!t.alt);
    feed("\033[?1049hNEW\033[?1049l");
    assert(t.screen[0][0].ch == 'X');
    feed("\033[2J\033[H");
    for (int i = 0; i < 32; i++)
        feed("a");
    assert(t.y == 0);
    feed("b");
    assert(t.y == 1 && t.screen[1][0].ch == 'b');
    feed("\033[2;");
    feed("3H!");
    assert(t.screen[1][2].ch == '!');
    feed("\033]0;ignored title\033\\");
    assert(t.state == 0);
    term_init(&t);
    for (int i = 0; i < 400; i++)
        feed("line\r\n");
    assert(t.history_count == 256);
    term_scroll_view(&t, 12);
    assert(term_row(&t, 0)[0].ch == 'l');
    term_init(&t);
    feed("\033[2;4r\033[4;1Hbottom\n");
    assert(t.screen[2][0].ch == 'b');
    assert(t.screen[0][0].ch == ' ');
    term_init(&t);
    feed("abcde\033[1;2H\033[2P");
    assert(t.screen[0][1].ch == 'd');
    feed("\033[999999999999999999999999D");
    assert(t.x == 0);
    term_init(&t);
    feed("\033(0qx\033(Bq");
    assert(t.screen[0][0].ch == '-' && t.screen[0][1].ch == '|' && t.screen[0][2].ch == 'q');
    feed("\033[6n");
    assert(t.reply_len && strstr(t.reply, "1;4R"));
    uint32_t random = 1234567;
    for (int i = 0; i < 100000; i++) {
        random = random * 1664525u + 1013904223u;
        char c = (char)(random >> 24);
        term_feed(&t, &c, 1);
        assert(t.x >= 0 && t.x < TERM_COLS && t.y >= 0 && t.y < TERM_ROWS);
        assert(t.top >= 0 && t.bottom < TERM_ROWS && t.top < t.bottom);
    }
    puts("terminal: sequences and 100,000 random input bytes passed");
    return 0;
}
