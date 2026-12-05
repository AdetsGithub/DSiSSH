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
    /* Local history remains available while a full-screen app is active. */
    term_init(&t);
    for (int i = 0; i < 40; i++) {
        char line[24];
        snprintf(line, sizeof line, "%02d\r\n", i);
        feed(line);
    }
    term_scroll_view(&t, 8);
    Cell saved_row[TERM_COLS];
    memcpy(saved_row, term_row(&t, 0), sizeof saved_row);
    feed("40\r\n");
    assert(t.view == 9);
    assert(!memcmp(saved_row, term_row(&t, 0), sizeof saved_row));
    feed("\033[?1049hAPP");
    assert(t.alt && t.view == 0 && term_row(&t, 0)[0].ch == 'A');
    term_scroll_view(&t, 8);
    assert(t.view == 8);
    assert(!memcmp(term_row(&t, 0), t.history[(t.history_next - 8 + TERM_HISTORY) % TERM_HISTORY],
                   sizeof saved_row));
    assert(!memcmp(term_row(&t, 8), t.alternate[0], sizeof saved_row));
    term_scroll_view(&t, -8);
    assert(t.view == 0 && term_row(&t, 0)[0].ch == 'A');
    term_scroll_view(&t, 8);
    feed("\033[?1049l");
    assert(!t.alt && t.view == 0);
    term_scroll_view(&t, 999);
    assert(t.view == t.history_count);
    term_scroll_view(&t, -999);
    assert(t.view == 0);
    /* Applications can reserve bottom rows and scroll the output region.
     * Lines leaving the top of that region must still reach local history. */
    term_init(&t);
    feed("\033[24;1HFOOTER\033[1;22r\033[H");
    for (int i = 0; i < 40; i++) {
        char line[24];
        snprintf(line, sizeof line, "%02d\r\n", i);
        feed(line);
    }
    assert(t.history_count == 19);
    term_scroll_view(&t, 8);
    assert(t.view == 8);
    assert(term_row(&t, 0)[0].ch == '1' && term_row(&t, 0)[1].ch == '1');
    term_scroll_view(&t, -8);
    assert(term_row(&t, 0)[0].ch == '1' && term_row(&t, 0)[1].ch == '9');
    assert(t.screen[23][0].ch == 'F');
    term_init(&t);
    feed("\033[2;4r\033[4;1Hbottom\n");
    assert(t.screen[2][0].ch == 'b');
    assert(t.screen[0][0].ch == ' ');
    assert(t.history_count == 0); /* Interior pane scrolling isn't shell history. */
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
    term_init(&t);
    feed("\033[5;6H\033[s\033[21;12H");
    /* Keyboard queries/push/pop must never trigger the CSI u cursor restore.
     * Feed fragmented packets as an SSH connection commonly delivers them. */
    feed("\033[?");
    feed("u");
    feed("\033[>1;");
    feed("2u");
    feed("\033[<");
    feed("u");
    feed("\033[=1u\033[1$u");
    assert(t.x == 11 && t.y == 20 && t.sx == 5 && t.sy == 4);
    feed("\033[u");
    assert(t.x == 5 && t.y == 4);
    feed("\033[4C");
    assert(t.x == 9);
    feed("\033[2a");
    assert(t.x == 11);
    feed("\033[999C");
    assert(t.x == 31);
    feed("\033[3D");
    assert(t.x == 28);
    /* Cleanup erases the footer, then pops the keyboard protocol. The shell
     * must resume below the retained output, with no old UI below its prompt. */
    term_init(&t);
    feed("\033[14;1HOLD APPLICATION CONTENT\033[22;1HAPP FOOTER");
    feed("\033[18;1H\033[J\033[<u"
         "remote$ ");
    assert(t.y == 17 && t.x == 8);
    assert(t.screen[17][0].ch == 'r');
    assert(t.screen[13][0].ch == 'O');
    for (int row = 18; row < TERM_ROWS; row++)
        for (int col = 0; col < TERM_COLS; col++)
            assert(t.screen[row][col].ch == ' ');
    /* Alternate-buffer enter/exit still restores the original shell cells
     * when keyboard controls are interleaved with the transition. */
    term_init(&t);
    feed("shell$ \033[?1049h\033[>1u");
    feed("\033[20;1HFULL SCREEN APP\033[<u\033[?1049l");
    assert(!t.alt && t.y == 0 && t.x == 7);
    assert(t.screen[0][0].ch == 's' && t.screen[19][0].ch == ' ');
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
