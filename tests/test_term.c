#include "dtm/terminal.h"

#include <locale.h>
#include <wchar.h>
#include <xkbcommon/xkbcommon-keysyms.h>

static int failures;

#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                    \
        }                                                                  \
    } while (0)

static char g_reply[256];
static char g_title[256];

static void cb_write(void *user, const char *data, size_t len)
{
    (void)user;
    if (len > sizeof g_reply - 1)
        len = sizeof g_reply - 1;
    memcpy(g_reply, data, len);
    g_reply[len] = '\0';
}

static void cb_title(void *user, const char *title)
{
    (void)user;
    snprintf(g_title, sizeof g_title, "%s", title);
}

static DtmTerminal *make_term(int rows, int cols)
{
    DtmTerminal *t = calloc(1, sizeof *t);
    DtmTermCallbacks cb = {0};
    cb.title = cb_title;
    cb.write = cb_write;
    if (!dtm_term_init(t, rows, cols, 100, cb, NULL)) {
        fprintf(stderr, "term init failed\n");
        exit(1);
    }
    return t;
}

static void feed(DtmTerminal *t, const char *s)
{
    dtm_term_feed(t, (const uint8_t *)s, strlen(s));
}

static uint32_t cp_at(DtmTerminal *t, int row, int col)
{
    DtmLine *line = dtm_term_line(t, row);
    if (!line || col < 0 || col >= line->cols)
        return 0;
    return line->cells[col].cp;
}

static const DtmCell *cell_at(DtmTerminal *t, int row, int col)
{
    DtmLine *line = dtm_term_line(t, row);
    if (!line || col < 0 || col >= line->cols)
        return NULL;
    return &line->cells[col];
}

static void test_basic(void)
{
    DtmTerminal *t = make_term(5, 20);
    feed(t, "hello");
    CHECK(cp_at(t, 0, 0) == 'h');
    CHECK(cp_at(t, 0, 4) == 'o');
    CHECK(t->cur_row == 0 && t->cur_col == 5);
    dtm_term_free(t);
    free(t);
}

static void test_controls(void)
{
    DtmTerminal *t = make_term(5, 20);
    feed(t, "abc\rXY");
    CHECK(cp_at(t, 0, 0) == 'X');
    CHECK(cp_at(t, 0, 1) == 'Y');
    CHECK(cp_at(t, 0, 2) == 'c');
    feed(t, "\bZ");
    CHECK(cp_at(t, 0, 1) == 'Z');
    dtm_term_free(t);
    free(t);
}

static void test_wrap(void)
{
    DtmTerminal *t = make_term(3, 5);
    feed(t, "abcdef");
    CHECK(cp_at(t, 0, 0) == 'a');
    CHECK(cp_at(t, 0, 4) == 'e');
    CHECK(cp_at(t, 1, 0) == 'f');
    CHECK(t->cur_row == 1 && t->cur_col == 1);
    dtm_term_free(t);
    free(t);
}

static void test_scrollback(void)
{
    DtmTerminal *t = make_term(2, 5);
    feed(t, "1\r\n2\r\n3");
    CHECK(dtm_term_history(t) == 1);
    CHECK(cp_at(t, 0, 0) == '2');
    CHECK(cp_at(t, 1, 0) == '3');
    dtm_term_scroll_view(t, 1);
    CHECK(cp_at(t, 0, 0) == '1');
    CHECK(!dtm_term_cursor_on(t));
    dtm_term_scroll_bottom(t);
    CHECK(cp_at(t, 0, 0) == '2');
    CHECK(dtm_term_cursor_on(t));
    dtm_term_free(t);
    free(t);
}

static void test_sgr(void)
{
    DtmTerminal *t = make_term(5, 20);
    feed(t, "\x1b[1;31mX");
    const DtmCell *c = cell_at(t, 0, 0);
    CHECK(c && c->fg == DTM_COLOR_INDEX(1));
    CHECK(c && (c->flags & DTM_ATTR_BOLD));

    feed(t, "\r\x1b[0m\x1b[38;2;1;2;3mY");
    c = cell_at(t, 0, 0);
    CHECK(c && c->fg == DTM_COLOR_RGB(1, 2, 3));
    CHECK(c && c->flags == 0);
    feed(t, "\x1b[0m");
    CHECK(t->fg == DTM_COLOR_DEFAULT);
    dtm_term_free(t);
    free(t);
}

static void test_cursor_address(void)
{
    DtmTerminal *t = make_term(5, 20);
    feed(t, "\x1b[2;3HA");
    CHECK(t->cur_row == 1 && t->cur_col == 3);
    CHECK(cp_at(t, 1, 2) == 'A');
    dtm_term_free(t);
    free(t);
}

static void test_wide(void)
{
    if (wcwidth(L'\u4F60') != 2) {
        fprintf(stderr, "skip wide test: locale has no double-width CJK\n");
        return;
    }
    DtmTerminal *t = make_term(5, 20);
    feed(t, "\u4F60");
    const DtmCell *a = cell_at(t, 0, 0);
    const DtmCell *b = cell_at(t, 0, 1);
    CHECK(a && a->cp == 0x4F60 && (a->flags & DTM_ATTR_WIDE));
    CHECK(b && (b->flags & DTM_ATTR_WIDE_CONT));
    CHECK(t->cur_col == 2);
    dtm_term_free(t);
    free(t);
}

static void test_alt_screen(void)
{
    DtmTerminal *t = make_term(5, 20);
    feed(t, "main");
    feed(t, "\x1b[?1049h");
    CHECK(t->in_alt);
    feed(t, "alt");
    CHECK(cp_at(t, 0, 0) == 'a');
    feed(t, "\x1b[?1049l");
    CHECK(!t->in_alt);
    CHECK(cp_at(t, 0, 0) == 'm');
    CHECK(cp_at(t, 0, 3) == 'n');
    CHECK(t->cur_col == 4);
    dtm_term_free(t);
    free(t);
}

static void test_dsr_da(void)
{
    DtmTerminal *t = make_term(5, 20);
    g_reply[0] = '\0';
    feed(t, "\x1b[6n");
    CHECK(strcmp(g_reply, "\x1b[1;1R") == 0);

    feed(t, "\x1b[3;4H\x1b[6n");
    CHECK(strcmp(g_reply, "\x1b[3;4R") == 0);

    g_reply[0] = '\0';
    feed(t, "\x1b[c");
    CHECK(strcmp(g_reply, "\x1b[?1;2c") == 0);
    dtm_term_free(t);
    free(t);
}

static void test_utf8_and_limits(void)
{
    DtmTerminal *t = make_term(3, 12);
    feed(t, "\xE0\x82\x80");
    CHECK(cp_at(t, 0, 0) == 0xFFFD);
    feed(t, "\xF0\x80\x82\x80");
    CHECK(cp_at(t, 0, 1) == 0xFFFD);
    feed(t, "\xC3\xA9");
    CHECK(cp_at(t, 0, 2) == 0x00E9);
    dtm_term_free(t);
    free(t);

    t = make_term(2, 12);
    char osc[160];
    int n = snprintf(osc, sizeof osc, "\x1b]");
    for (int i = 0; i < 98; i++)
        osc[n++] = '9';
    snprintf(osc + n, sizeof osc - (size_t)n, ";x\x07");
    feed(t, osc);
    CHECK(t->title[0] == '\0');
    dtm_term_free(t);
    free(t);

    t = make_term(2, 12);
    feed(t, "a\r\nb\r\nc\r\nd");
    dtm_term_scroll_view(t, 1);
    feed(t, "\x1b[3J");
    CHECK(t->view_offset == 0);
    CHECK(t->grid->history == 0);
    feed(t, "\x1b[999999S");
    dtm_term_free(t);
    free(t);
}

static void test_osc_title(void)
{
    DtmTerminal *t = make_term(5, 20);
    g_title[0] = '\0';
    feed(t, "\x1b]2;Hi there\x07");
    CHECK(strcmp(t->title, "Hi there") == 0);
    CHECK(strcmp(g_title, "Hi there") == 0);
    /* OSC 1 is the short tab title; it must not replace the window title. */
    feed(t, "\x1b]1;Hi\x07");
    CHECK(strcmp(t->title, "Hi there") == 0);
    dtm_term_free(t);
    free(t);

    t = make_term(5, 20);
    feed(t, "\x1b]1;Only tab\x07");
    CHECK(strcmp(t->title, "Only tab") == 0);
    dtm_term_free(t);
    free(t);
}

static void test_grid_resize_anchor(void)
{
    DtmGrid g;
    CHECK(dtm_grid_init(&g, 3, 8, 4));
    for (int r = 0; r < 3; r++)
        dtm_grid_visible_line(&g, r)->cells[0].cp = (uint32_t)('A' + r);

    CHECK(dtm_grid_resize(&g, 2, 8));
    CHECK(g.rows == 2 && g.history == 1);
    CHECK(dtm_grid_visible_line(&g, 0)->cells[0].cp == 'B');
    CHECK(dtm_grid_visible_line(&g, 1)->cells[0].cp == 'C');
    CHECK(dtm_grid_abs_line(&g, -1)->cells[0].cp == 'A');

    CHECK(dtm_grid_resize(&g, 4, 8));
    CHECK(g.rows == 4 && g.history == 1);
    CHECK(dtm_grid_visible_line(&g, 0)->cells[0].cp == 'B');
    CHECK(dtm_grid_visible_line(&g, 1)->cells[0].cp == 'C');
    CHECK(dtm_grid_visible_line(&g, 2)->cells[0].cp == ' ');
    CHECK(dtm_grid_abs_line(&g, -1)->cells[0].cp == 'A');
    dtm_grid_free(&g);

    DtmGrid lazy;
    CHECK(dtm_grid_init(&lazy, 3, 8, 10000));
    CHECK(lazy.cap < lazy.rows + lazy.scrollback);
    for (int i = 0; i < 1000; i++)
        dtm_grid_scroll_up(&lazy, 0, 2, 1);
    CHECK(lazy.history == 1000);
    CHECK(lazy.cap >= lazy.rows + lazy.history);
    dtm_grid_free(&lazy);

    DtmTerminal *t = make_term(3, 12);
    feed(t, "A\r\nB\r\nC");
    CHECK(dtm_term_resize(t, 2, 12));
    CHECK(t->cur_row == 1);
    CHECK(cp_at(t, 0, 0) == 'B');
    CHECK(cp_at(t, 1, 0) == 'C');
    dtm_term_free(t);
    free(t);
}

static void test_keys(void)
{
    DtmTerminal *t = make_term(5, 20);
    char buf[64];

    size_t n = dtm_term_encode_key(t, XKB_KEY_Up, 0, buf, sizeof buf);
    CHECK(n == 3 && memcmp(buf, "\x1b[A", 3) == 0);

    feed(t, "\x1b[?1h");
    n = dtm_term_encode_key(t, XKB_KEY_Up, 0, buf, sizeof buf);
    CHECK(n == 3 && memcmp(buf, "\x1bOA", 3) == 0);

    n = dtm_term_encode_key(t, 'c', DTM_MOD_CTRL, buf, sizeof buf);
    CHECK(n == 1 && buf[0] == 0x03);

    n = dtm_term_encode_key(t, 'd', DTM_MOD_CTRL, buf, sizeof buf);
    CHECK(n == 1 && buf[0] == 0x04);

    n = dtm_term_encode_key(t, XKB_KEY_Control_L, DTM_MOD_CTRL, buf,
                           sizeof buf);
    CHECK(n == 0);
    n = dtm_term_encode_key(t, XKB_KEY_Shift_L, DTM_MOD_SHIFT, buf,
                           sizeof buf);
    CHECK(n == 0);

    n = dtm_term_encode_key(t, 'x', DTM_MOD_ALT, buf, sizeof buf);
    CHECK(n == 2 && buf[0] == 0x1b && buf[1] == 'x');

    n = dtm_term_encode_key(t, XKB_KEY_Tab, DTM_MOD_SHIFT, buf, sizeof buf);
    CHECK(n == 3 && memcmp(buf, "\x1b[Z", 3) == 0);

    n = dtm_term_encode_key(t, XKB_KEY_F1, 0, buf, sizeof buf);
    CHECK(n == 3 && memcmp(buf, "\x1bOP", 3) == 0);
    dtm_term_free(t);
    free(t);
}

static void test_erase_insert(void)
{
    DtmTerminal *t = make_term(5, 20);
    feed(t, "abcdef");
    feed(t, "\x1b[1;1H\x1b[2P");
    CHECK(cp_at(t, 0, 0) == 'c');
    CHECK(cp_at(t, 0, 3) == 'f');

    feed(t, "\x1b[1;1H\x1b[2@");
    CHECK(cp_at(t, 0, 0) == ' ');
    CHECK(cp_at(t, 0, 2) == 'c');

    feed(t, "\x1b[1;1H\x1b[K");
    CHECK(cp_at(t, 0, 0) == ' ');
    CHECK(t->bg == DTM_COLOR_DEFAULT);
    dtm_term_free(t);
    free(t);
}

static void test_margins(void)
{
    DtmTerminal *t = make_term(4, 10);
    feed(t, "\x1b[2;3r");
    CHECK(t->top == 1 && t->bottom == 2);
    feed(t, "\x1b[2;1H\x1b[2M");
    /* Deleting two lines inside the 2-row margin leaves the cursor row blank. */
    CHECK(cp_at(t, 1, 0) == ' ');
    feed(t, "\x1b[r");
    CHECK(t->top == 0 && t->bottom == 3);
    dtm_term_free(t);
    free(t);
}

static void test_text_range(void)
{
    DtmTerminal *t = make_term(3, 20);
    feed(t, "hello world");
    char *s = dtm_term_text_range(t, 0, 0, 0, 4);
    CHECK(s && strcmp(s, "hello") == 0);
    free(s);
    s = dtm_term_text_range(t, 0, 6, 0, 10);
    CHECK(s && strcmp(s, "world") == 0);
    free(s);
    s = dtm_term_text_range(t, 0, 0, 0, 19);
    CHECK(s && strcmp(s, "hello world") == 0);
    free(s);

    feed(t, "\r\nsecond");
    s = dtm_term_text_range(t, 0, 0, 1, 19);
    CHECK(s && strcmp(s, "hello world\nsecond") == 0);
    free(s);
    dtm_term_free(t);
    free(t);

    t = make_term(2, 10);
    feed(t, "one\r\ntwo\r\nthree");
    s = dtm_term_text_range(t, -1, 0, 1, 9);
    CHECK(s && strcmp(s, "one\ntwo\nthree") == 0);
    free(s);
    dtm_term_free(t);
    free(t);

    if (wcwidth(L'\u4F60') == 2) {
        t = make_term(2, 10);
        feed(t, "\u4F60a");
        s = dtm_term_text_range(t, 0, 0, 0, 3);
        CHECK(s && strcmp(s, "\u4F60a") == 0);
        free(s);
        dtm_term_free(t);
        free(t);
    }

    t = make_term(2, 10);
    feed(t, "e\xcc\x81");
    s = dtm_term_text_range(t, 0, 0, 0, 2);
    CHECK(s && strcmp(s, "e\xcc\x81") == 0);
    free(s);
    dtm_term_free(t);
    free(t);
}

int main(void)
{
    setlocale(LC_ALL, "");

    test_basic();
    test_controls();
    test_grid_resize_anchor();
    test_utf8_and_limits();
    test_wrap();
    test_scrollback();
    test_sgr();
    test_cursor_address();
    test_wide();
    test_alt_screen();
    test_dsr_da();
    test_osc_title();
    test_keys();
    test_erase_insert();
    test_margins();
    test_text_range();

    if (failures) {
        fprintf(stderr, "%d test(s) failed\n", failures);
        return 1;
    }
    printf("all terminal tests passed\n");
    return 0;
}
