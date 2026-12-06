#include "terminal.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static Terminal t;
static void feed(const char *s) {
    term_feed(&t, s, strlen(s));
}
static void wheel(int delta, const char *event) {
    char out[128];
    size_t length = strlen(event);
    size_t n = term_scroll_input(&t, delta, out, sizeof out);
    assert(n == 8 * length);
    for (size_t i = 0; i < n; i += length)
        assert(!memcmp(out + i, event, length));
    assert(t.view == 0);
}
int main(void) {
    term_init(&t);
    for (int i = 0; i < 100; i++)
        feed("shell output\r\n");
    char out[128];
    assert(term_scroll_input(&t, 8, out, sizeof out) == 0 && t.view == 8);
    assert(term_scroll_input(&t, -8, out, sizeof out) == 0 && t.view == 0);
    /* Full-screen application setup: alternate screen, mouse capture, SGR.
     * The remote app redraws its own transcript; shell history must not move. */
    feed("\033[?1049h\033[?1007l\033[?1000h\033[?1002h\033[?1003h\033[?1006h");
    assert(t.alt && t.mouse_modes && t.mouse_sgr);
    wheel(8, "\033[<64;16;8M");
    wheel(-8, "\033[<65;16;8M");
    /* A short buffer holds complete reports only. */
    memset(out, 'X', sizeof out);
    assert(term_scroll_input(&t, 8, out, 12) == 11);
    assert(out[11] == 'X');
    assert(term_scroll_input(&t, 8, out, 0) == 0);
    /* Cleanup can be fragmented over SSH packets. All capture modes must
     * be disabled before returning to local shell scrollback. */
    feed("\033[?1003l\033[?1002l\033[?1000");
    feed("l\033[?1006l\033[?1049l");
    assert(!t.alt && !t.mouse_modes && !t.mouse_sgr);
    assert(term_scroll_input(&t, 8, out, sizeof out) == 0 && t.view == 8);
    term_scroll_view(&t, -8);
    /* Legacy mouse reporting is six bytes per event and needs no release. */
    feed("\033[?1000h");
    wheel(8, "\033[M`0(");
    wheel(-8, "\033[Ma0(");
    feed("\033[?1000l\033[?1006h");
    assert(term_scroll_input(&t, 8, out, sizeof out) == 0 && t.view == 8);
    /* An app starting while local history is open must become visible when
     * its wheel handler takes over the scrolling gesture. */
    feed("\033[?1000h");
    wheel(8, "\033[<64;16;8M");
    term_init(&t);
    assert(!t.mouse_modes && !t.mouse_sgr);
    puts("terminal scroll: shell history and application wheel routing passed");
    return 0;
}
