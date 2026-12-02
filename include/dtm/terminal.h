#ifndef DTM_TERMINAL_H
#define DTM_TERMINAL_H

#include "dtm/grid.h"
#include "dtm/vt.h"
#include "dtm/input.h"

typedef struct {
    void *user;
    void (*title)(void *user, const char *title);
    void (*bell)(void *user);
    void (*write)(void *user, const char *data, size_t len);
} DtmTermCallbacks;

typedef struct DtmTerminal {
    DtmGrid main;
    DtmGrid alt;
    DtmGrid *grid;

    DtmVt vt;
    DtmTermCallbacks cb;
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
} DtmTerminal;

bool dtm_term_init(DtmTerminal *t, int rows, int cols, int scrollback,
                  DtmTermCallbacks cb, void *cb_user);
void dtm_term_free(DtmTerminal *t);
void dtm_term_feed(DtmTerminal *t, const uint8_t *data, size_t n);
bool dtm_term_resize(DtmTerminal *t, int rows, int cols);

void dtm_term_scroll_view(DtmTerminal *t, int delta);
void dtm_term_scroll_to(DtmTerminal *t, int offset);
void dtm_term_scroll_top(DtmTerminal *t);
void dtm_term_scroll_bottom(DtmTerminal *t);

DtmLine *dtm_term_line(DtmTerminal *t, int row);
bool dtm_term_cursor_on(const DtmTerminal *t);
int dtm_term_history(const DtmTerminal *t);

size_t dtm_term_encode_key(DtmTerminal *t, uint32_t keysym, uint8_t mods,
                          char *out, size_t cap);
size_t dtm_term_encode_mouse(DtmTerminal *t, int button, int col, int row,
                            bool press, bool motion, uint8_t mods,
                            char *out, size_t cap);

/* Extract UTF-8 text from absolute logical rows (relative to the bottom,
 * negative = scrollback). Columns are inclusive, trailing spaces trimmed.
 * Returns a malloc'ed string or NULL. */
char *dtm_term_text_range(DtmTerminal *t, int row0, int col0, int row1, int col1);

#endif
