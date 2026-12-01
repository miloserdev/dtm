#ifndef CTERM_TERMINAL_H
#define CTERM_TERMINAL_H

#include "cterm/grid.h"
#include "cterm/vt.h"
#include "cterm/input.h"

typedef struct {
    void *user;
    void (*title)(void *user, const char *title);
    void (*bell)(void *user);
    void (*write)(void *user, const char *data, size_t len);
} CtTermCallbacks;

typedef struct CtTerminal {
    CtGrid main;
    CtGrid alt;
    CtGrid *grid;

    CtVt vt;
    CtTermCallbacks cb;
    void *cb_user;

    int rows, cols;
    int cur_row, cur_col;
    uint32_t fg, bg;
    uint16_t attrs;

    int top, bottom;      /* scroll margins, inclusive */
    bool origin;
    bool autowrap;
    bool wrap_pending;
    bool insert_mode;
    bool lnm;             /* linefeed/newline mode */
    int g0_charset;       /* 0 = ASCII, 1 = DEC special graphics */

    bool cursor_visible;
    int cursor_style;     /* 0 block, 1 underline, 2 bar */

    bool app_cursor_keys;
    bool keypad_app;

    bool bracketed_paste;
    int mouse_mode;       /* 0 off, 1 X10, 2 button, 3 any */
    bool mouse_sgr;

    bool in_alt;
    int view_offset;

    int saved_row, saved_col;
    uint32_t saved_fg, saved_bg;
    uint16_t saved_attrs;
    bool saved_origin;
    int saved_charset;
    bool saved_valid;

    uint8_t *tabstops;
    int ntabstops;

    char title[256];
} CtTerminal;

bool ct_term_init(CtTerminal *t, int rows, int cols, int scrollback,
                  CtTermCallbacks cb, void *cb_user);
void ct_term_free(CtTerminal *t);
void ct_term_feed(CtTerminal *t, const uint8_t *data, size_t n);
bool ct_term_resize(CtTerminal *t, int rows, int cols);

void ct_term_scroll_view(CtTerminal *t, int delta);
void ct_term_scroll_to(CtTerminal *t, int offset);
void ct_term_scroll_top(CtTerminal *t);
void ct_term_scroll_bottom(CtTerminal *t);

CtLine *ct_term_line(CtTerminal *t, int row);
bool ct_term_cursor_on(const CtTerminal *t);
int ct_term_history(const CtTerminal *t);

size_t ct_term_encode_key(CtTerminal *t, uint32_t keysym, uint8_t mods,
                          char *out, size_t cap);
size_t ct_term_encode_mouse(CtTerminal *t, int button, int col, int row,
                            bool press, bool motion, uint8_t mods,
                            char *out, size_t cap);

/* Extract UTF-8 text from absolute logical rows (relative to the bottom,
 * negative = scrollback). Columns are inclusive, trailing spaces trimmed.
 * Returns a malloc'ed string or NULL. */
char *ct_term_text_range(CtTerminal *t, int row0, int col0, int row1, int col1);

#endif
