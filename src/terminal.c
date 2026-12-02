#include "dtm/terminal.h"

#include <ctype.h>
#include <stdarg.h>
#include <wchar.h>
#include <xkbcommon/xkbcommon-keysyms.h>

/* DEC special graphics, 0x60..0x7f. */
static const uint32_t k_dec_graphics[32] = {
    0x25C6, 0x2592, 0x2409, 0x240C, 0x240D, 0x240A, 0x00B0, 0x00B1,
    0x2424, 0x240B, 0x2518, 0x2510, 0x250C, 0x2514, 0x253C, 0x23BA,
    0x23BB, 0x2500, 0x23BC, 0x23BD, 0x251C, 0x2524, 0x2534, 0x252C,
    0x2502, 0x2264, 0x2265, 0x03C0, 0x2260, 0x00A3, 0x00B7, 0x0020,
};

static int arg(const DtmCsi *c, int i, int def)
{
    if (i >= c->nparams)
        return def;
    return c->params[i] < 0 ? def : (int)c->params[i];
}

static int argn(const DtmCsi *c, int i)
{
    int v = arg(c, i, 1);
    return v < 1 ? 1 : v;
}

static void respond(DtmTerminal *t, const char *s)
{
    if (t->cb.write)
        t->cb.write(t->cb_user, s, strlen(s));
}

static void save_cursor(DtmTerminal *t)
{
    t->saved_row = t->cur_row;
    t->saved_col = t->cur_col;
    t->saved_fg = t->fg;
    t->saved_bg = t->bg;
    t->saved_attrs = t->attrs;
    t->saved_origin = t->origin;
    t->saved_charset = t->g0_charset;
    t->saved_valid = true;
}

static void restore_cursor(DtmTerminal *t)
{
    if (!t->saved_valid)
        return;
    t->cur_row = dtm_clampi(t->saved_row, 0, t->grid->rows - 1);
    t->cur_col = dtm_clampi(t->saved_col, 0, t->grid->cols - 1);
    t->fg = t->saved_fg;
    t->bg = t->saved_bg;
    t->attrs = t->saved_attrs;
    t->origin = t->saved_origin;
    t->g0_charset = t->saved_charset;
    t->wrap_pending = false;
}

static void erase_cells(DtmTerminal *t, int row, int col, int n)
{
    if (row < 0 || row >= t->grid->rows)
        return;
    DtmLine *line = dtm_grid_visible_line(t->grid, row);
    if (!line)
        return;
    if (col < 0) {
        n += col;
        col = 0;
    }
    if (col >= line->cols || n <= 0)
        return;
    if (col + n > line->cols)
        n = line->cols - col;
    for (int i = 0; i < n; i++) {
        DtmCell *c = &line->cells[col + i];
        c->cp = ' ';
        c->comb = 0;
        c->fg = DTM_COLOR_DEFAULT;
        c->bg = t->bg;
        c->flags = 0;
    }
}

static void blank_rows(DtmTerminal *t, int r0, int r1)
{
    if (r0 < 0) r0 = 0;
    if (r1 >= t->grid->rows) r1 = t->grid->rows - 1;
    for (int r = r0; r <= r1; r++) {
        DtmLine *line = dtm_grid_visible_line(t->grid, r);
        if (line)
            dtm_grid_blank_line(line, DTM_COLOR_DEFAULT, t->bg, 0);
    }
}

static void line_insert(DtmTerminal *t, int col, int n)
{
    DtmLine *line = dtm_grid_visible_line(t->grid, t->cur_row);
    if (!line || n <= 0)
        return;
    if (col < 0) col = 0;
    if (col >= line->cols)
        return;
    if (n > line->cols - col)
        n = line->cols - col;
    memmove(&line->cells[col + n], &line->cells[col],
            (size_t)(line->cols - col - n) * sizeof *line->cells);
    for (int i = 0; i < n; i++) {
        DtmCell *c = &line->cells[col + i];
        c->cp = ' ';
        c->comb = 0;
        c->fg = DTM_COLOR_DEFAULT;
        c->bg = t->bg;
        c->flags = 0;
    }
}

static void line_delete(DtmTerminal *t, int col, int n)
{
    DtmLine *line = dtm_grid_visible_line(t->grid, t->cur_row);
    if (!line || n <= 0)
        return;
    if (col < 0) col = 0;
    if (col >= line->cols)
        return;
    if (n > line->cols - col)
        n = line->cols - col;
    memmove(&line->cells[col], &line->cells[col + n],
            (size_t)(line->cols - col - n) * sizeof *line->cells);
    for (int i = line->cols - n; i < line->cols; i++) {
        DtmCell *c = &line->cells[i];
        c->cp = ' ';
        c->comb = 0;
        c->fg = DTM_COLOR_DEFAULT;
        c->bg = t->bg;
        c->flags = 0;
    }
}

static void linefeed(DtmTerminal *t)
{
    t->wrap_pending = false;
    if (t->cur_row == t->bottom)
        dtm_grid_scroll_up(t->grid, t->top, t->bottom, 1);
    else if (t->cur_row < t->grid->rows - 1)
        t->cur_row++;
}

static void reverse_index(DtmTerminal *t)
{
    t->wrap_pending = false;
    if (t->cur_row == t->top)
        dtm_grid_scroll_down(t->grid, t->top, t->bottom, 1);
    else if (t->cur_row > 0)
        t->cur_row--;
}

static void tab_next(DtmTerminal *t)
{
    int c = t->cur_col + 1;
    while (c < t->grid->cols - 1) {
        if (c < t->ntabstops && t->tabstops[c])
            break;
        c++;
    }
    if (c > t->grid->cols - 1)
        c = t->grid->cols - 1;
    t->cur_col = c;
    t->wrap_pending = false;
}

static void tab_prev(DtmTerminal *t)
{
    int c = t->cur_col - 1;
    while (c > 0) {
        if (c < t->ntabstops && t->tabstops[c])
            break;
        c--;
    }
    t->cur_col = c < 0 ? 0 : c;
    t->wrap_pending = false;
}

static uint32_t map_charset(DtmTerminal *t, uint32_t cp)
{
    if (t->g0_charset && cp >= 0x60 && cp <= 0x7f)
        return k_dec_graphics[cp - 0x60];
    return cp;
}

static void combine_prev(DtmTerminal *t, uint32_t cp)
{
    int col = t->wrap_pending ? t->cur_col : t->cur_col - 1;
    if (col < 0)
        return;
    DtmLine *line = dtm_grid_visible_line(t->grid, t->cur_row);
    if (!line || col >= line->cols)
        return;
    DtmCell *cell = &line->cells[col];
    if ((cell->flags & DTM_ATTR_WIDE_CONT) && col > 0)
        cell = &line->cells[col - 1];
    if (cell->comb == 0)
        cell->comb = cp;
}

static void do_print(void *user, uint32_t cp)
{
    DtmTerminal *t = user;
    cp = map_charset(t, cp);

    int w = wcwidth((wchar_t)cp);
    if (w < 0)
        w = 1;
    if (w == 0) {
        combine_prev(t, cp);
        return;
    }

    if (t->wrap_pending) {
        if (t->autowrap) {
            linefeed(t);
            t->cur_col = 0;
        }
        t->wrap_pending = false;
    }

    if (w == 2 && t->cur_col >= t->grid->cols - 1) {
        if (t->autowrap) {
            linefeed(t);
            t->cur_col = 0;
        } else {
            w = 1;
        }
    }

    DtmLine *line = dtm_grid_visible_line(t->grid, t->cur_row);
    if (!line)
        return;
    if (t->insert_mode)
        line_insert(t, t->cur_col, w);

    DtmCell *cell = &line->cells[t->cur_col];
    cell->cp = cp;
    cell->comb = 0;
    cell->fg = t->fg;
    cell->bg = t->bg;
    cell->flags = (uint16_t)((t->attrs & ~(DTM_ATTR_WIDE | DTM_ATTR_WIDE_CONT)) |
                             (w == 2 ? DTM_ATTR_WIDE : 0));
    if (w == 2 && t->cur_col + 1 < line->cols) {
        DtmCell *c2 = &line->cells[t->cur_col + 1];
        c2->cp = 0;
        c2->comb = 0;
        c2->fg = t->fg;
        c2->bg = t->bg;
        c2->flags = DTM_ATTR_WIDE_CONT;
    }

    t->cur_col += w;
    if (t->cur_col >= t->grid->cols) {
        t->cur_col = t->grid->cols - 1;
        t->wrap_pending = true;
    }
}

static void do_execute(void *user, uint8_t b)
{
    DtmTerminal *t = user;
    switch (b) {
    case 0x07:
        if (t->cb.bell)
            t->cb.bell(t->cb_user);
        break;
    case 0x08:
        t->wrap_pending = false;
        if (t->cur_col > 0)
            t->cur_col--;
        break;
    case 0x09:
        tab_next(t);
        break;
    case 0x0A:
    case 0x0B:
    case 0x0C:
        if (t->lnm)
            t->cur_col = 0;
        linefeed(t);
        break;
    case 0x0D:
        t->cur_col = 0;
        t->wrap_pending = false;
        break;
    case 0x0E: /* SO: G1, unsupported */
    case 0x0F: /* SI */
        break;
    default:
        break;
    }
}

static void alt_enter(DtmTerminal *t, bool save)
{
    if (t->in_alt)
        return;
    if (save)
        save_cursor(t);
    dtm_grid_resize(&t->alt, t->grid->rows, t->grid->cols);
    dtm_grid_clear(&t->alt);
    t->grid = &t->alt;
    t->in_alt = true;
    t->cur_row = 0;
    t->cur_col = 0;
    t->top = 0;
    t->bottom = t->rows - 1;
    t->wrap_pending = false;
    t->view_offset = 0;
}

static void alt_exit(DtmTerminal *t, bool restore)
{
    if (!t->in_alt)
        return;
    t->grid = &t->main;
    t->in_alt = false;
    t->top = 0;
    t->bottom = t->rows - 1;
    t->view_offset = 0;
    t->wrap_pending = false;
    if (restore)
        restore_cursor(t);
    else {
        t->cur_row = dtm_clampi(t->cur_row, 0, t->rows - 1);
        t->cur_col = dtm_clampi(t->cur_col, 0, t->cols - 1);
    }
}

static void hard_reset(DtmTerminal *t)
{
    dtm_grid_reset(&t->main);
    dtm_grid_reset(&t->alt);
    t->grid = &t->main;
    t->in_alt = false;
    t->fg = DTM_COLOR_DEFAULT;
    t->bg = DTM_COLOR_DEFAULT;
    t->attrs = 0;
    t->cur_row = 0;
    t->cur_col = 0;
    t->top = 0;
    t->bottom = t->rows - 1;
    t->origin = false;
    t->autowrap = true;
    t->wrap_pending = false;
    t->insert_mode = false;
    t->lnm = false;
    t->g0_charset = 0;
    t->cursor_visible = true;
    t->cursor_style = 0;
    t->app_cursor_keys = false;
    t->bracketed_paste = false;
    t->mouse_mode = 0;
    t->mouse_sgr = false;
    t->view_offset = 0;
    t->saved_valid = false;
    for (int i = 0; i < t->ntabstops; i++)
        t->tabstops[i] = (i > 0 && i % 8 == 0);
    t->title[0] = '\0';
}

static void decaln(DtmTerminal *t)
{
    for (int r = 0; r < t->grid->rows; r++) {
        DtmLine *line = dtm_grid_visible_line(t->grid, r);
        if (!line)
            continue;
        for (int c = 0; c < line->cols; c++) {
            line->cells[c].cp = 'E';
            line->cells[c].comb = 0;
            line->cells[c].fg = DTM_COLOR_DEFAULT;
            line->cells[c].bg = DTM_COLOR_DEFAULT;
            line->cells[c].flags = 0;
        }
    }
    t->cur_row = 0;
    t->cur_col = 0;
    t->top = 0;
    t->bottom = t->grid->rows - 1;
    t->wrap_pending = false;
}

static void do_sgr(DtmTerminal *t, const DtmCsi *c)
{
    if (c->nparams == 0) {
        t->attrs = 0;
        t->fg = DTM_COLOR_DEFAULT;
        t->bg = DTM_COLOR_DEFAULT;
        return;
    }
    for (int i = 0; i < c->nparams; i++) {
        int v = c->params[i] < 0 ? 0 : (int)c->params[i];
        switch (v) {
        case 0:
            t->attrs = 0;
            t->fg = DTM_COLOR_DEFAULT;
            t->bg = DTM_COLOR_DEFAULT;
            break;
        case 1: t->attrs |= DTM_ATTR_BOLD; break;
        case 2: t->attrs |= DTM_ATTR_DIM; break;
        case 3: t->attrs |= DTM_ATTR_ITALIC; break;
        case 4: t->attrs |= DTM_ATTR_UNDERLINE; break;
        case 5: t->attrs |= DTM_ATTR_BLINK; break;
        case 7: t->attrs |= DTM_ATTR_REVERSE; break;
        case 8: t->attrs |= DTM_ATTR_HIDDEN; break;
        case 9: t->attrs |= DTM_ATTR_STRIKE; break;
        case 22: t->attrs &= (uint16_t)~(DTM_ATTR_BOLD | DTM_ATTR_DIM); break;
        case 23: t->attrs &= (uint16_t)~DTM_ATTR_ITALIC; break;
        case 24: t->attrs &= (uint16_t)~DTM_ATTR_UNDERLINE; break;
        case 25: t->attrs &= (uint16_t)~DTM_ATTR_BLINK; break;
        case 27: t->attrs &= (uint16_t)~DTM_ATTR_REVERSE; break;
        case 28: t->attrs &= (uint16_t)~DTM_ATTR_HIDDEN; break;
        case 29: t->attrs &= (uint16_t)~DTM_ATTR_STRIKE; break;
        case 30: case 31: case 32: case 33:
        case 34: case 35: case 36: case 37:
            t->fg = DTM_COLOR_INDEX(v - 30);
            break;
        case 39: t->fg = DTM_COLOR_DEFAULT; break;
        case 40: case 41: case 42: case 43:
        case 44: case 45: case 46: case 47:
            t->bg = DTM_COLOR_INDEX(v - 40);
            break;
        case 49: t->bg = DTM_COLOR_DEFAULT; break;
        case 90: case 91: case 92: case 93:
        case 94: case 95: case 96: case 97:
            t->fg = DTM_COLOR_INDEX(v - 90 + 8);
            break;
        case 100: case 101: case 102: case 103:
        case 104: case 105: case 106: case 107:
            t->bg = DTM_COLOR_INDEX(v - 100 + 8);
            break;
        case 38:
        case 48: {
            uint32_t color = 0;
            bool have = false;
            if (i + 1 < c->nparams && c->params[i + 1] == 5) {
                int idx = arg(c, i + 2, -1);
                if (idx >= 0 && idx <= 255) {
                    color = DTM_COLOR_INDEX(idx);
                    have = true;
                }
                i += 2;
            } else if (i + 1 < c->nparams && c->params[i + 1] == 2) {
                int r = -1, g = -1, b = -1;
                if (i + 2 < c->nparams && c->params[i + 2] < 0 &&
                    i + 5 < c->nparams) {
                    r = (int)c->params[i + 3];
                    g = (int)c->params[i + 4];
                    b = (int)c->params[i + 5];
                    i += 5;
                } else if (i + 4 < c->nparams) {
                    r = (int)c->params[i + 2];
                    g = (int)c->params[i + 3];
                    b = (int)c->params[i + 4];
                    i += 4;
                }
                if (r >= 0) {
                    color = DTM_COLOR_RGB(dtm_clampi(r, 0, 255),
                                         dtm_clampi(g, 0, 255),
                                         dtm_clampi(b, 0, 255));
                    have = true;
                }
            }
            if (have) {
                if (v == 38)
                    t->fg = color;
                else
                    t->bg = color;
            }
            break;
        }
        default:
            break;
        }
    }
}

static void set_private_mode(DtmTerminal *t, int mode, bool on)
{
    switch (mode) {
    case 1: t->app_cursor_keys = on; break;
    case 6:
        t->origin = on;
        t->cur_row = on ? t->top : 0;
        t->cur_col = 0;
        t->wrap_pending = false;
        break;
    case 7:
        t->autowrap = on;
        if (!on)
            t->wrap_pending = false;
        break;
    case 12: break; /* cursor blink */
    case 25: t->cursor_visible = on; break;
    case 47:
    case 1047:
        if (on) alt_enter(t, false);
        else alt_exit(t, false);
        break;
    case 1048:
        if (on) save_cursor(t);
        else restore_cursor(t);
        break;
    case 1049:
        if (on) alt_enter(t, true);
        else alt_exit(t, true);
        break;
    case 1000:
    case 1002:
    case 1003:
        t->mouse_mode = on ? mode : 0;
        break;
    case 1006: t->mouse_sgr = on; break;
    case 2004: t->bracketed_paste = on; break;
    default: break;
    }
}

static void set_mode(DtmTerminal *t, const DtmCsi *c, bool on)
{
    if (c->priv == '?') {
        for (int i = 0; i < c->nparams; i++) {
            if (c->params[i] >= 0)
                set_private_mode(t, (int)c->params[i], on);
        }
        return;
    }
    for (int i = 0; i < c->nparams; i++) {
        int v = c->params[i] < 0 ? 0 : (int)c->params[i];
        if (v == 4) {
            t->insert_mode = on;
        } else if (v == 20) {
            t->lnm = on;
        }
    }
}

static void do_csi(void *user, const DtmCsi *c)
{
    DtmTerminal *t = user;
    int n = argn(c, 0);

    switch (c->final) {
    case '@':
        line_insert(t, t->cur_col, n);
        break;
    case 'A':
        t->cur_row = dtm_clampi(t->cur_row - n, 0, t->grid->rows - 1);
        t->wrap_pending = false;
        break;
    case 'B':
    case 'e':
        t->cur_row = dtm_clampi(t->cur_row + n, 0, t->grid->rows - 1);
        t->wrap_pending = false;
        break;
    case 'C':
    case 'a':
        t->cur_col = dtm_clampi(t->cur_col + n, 0, t->grid->cols - 1);
        t->wrap_pending = false;
        break;
    case 'D':
        t->cur_col = dtm_clampi(t->cur_col - n, 0, t->grid->cols - 1);
        t->wrap_pending = false;
        break;
    case 'E':
        t->cur_row = dtm_clampi(t->cur_row + n, 0, t->grid->rows - 1);
        t->cur_col = 0;
        t->wrap_pending = false;
        break;
    case 'F':
        t->cur_row = dtm_clampi(t->cur_row - n, 0, t->grid->rows - 1);
        t->cur_col = 0;
        t->wrap_pending = false;
        break;
    case 'G':
    case '`':
        t->cur_col = dtm_clampi(arg(c, 0, 1) - 1, 0, t->grid->cols - 1);
        t->wrap_pending = false;
        break;
    case 'H':
    case 'f': {
        int row = arg(c, 0, 1) - 1;
        int col = arg(c, 1, 1) - 1;
        if (row < 0) row = 0;
        if (col < 0) col = 0;
        if (t->origin) {
            row += t->top;
            if (row > t->bottom)
                row = t->bottom;
        } else if (row >= t->grid->rows) {
            row = t->grid->rows - 1;
        }
        if (col >= t->grid->cols)
            col = t->grid->cols - 1;
        t->cur_row = row;
        t->cur_col = col;
        t->wrap_pending = false;
        break;
    }
    case 'I':
        for (int i = 0; i < n; i++)
            tab_next(t);
        break;
    case 'Z':
        for (int i = 0; i < n; i++)
            tab_prev(t);
        break;
    case 'J': {
        int mode = arg(c, 0, 0);
        if (mode == 0) {
            erase_cells(t, t->cur_row, t->cur_col, t->grid->cols - t->cur_col);
            blank_rows(t, t->cur_row + 1, t->grid->rows - 1);
        } else if (mode == 1) {
            blank_rows(t, 0, t->cur_row - 1);
            erase_cells(t, t->cur_row, 0, t->cur_col + 1);
        } else if (mode == 2) {
            blank_rows(t, 0, t->grid->rows - 1);
        } else if (mode == 3) {
            dtm_grid_clear_scrollback(t->grid);
            t->view_offset = 0;
        }
        break;
    }
    case 'K': {
        int mode = arg(c, 0, 0);
        if (mode == 0)
            erase_cells(t, t->cur_row, t->cur_col, t->grid->cols - t->cur_col);
        else if (mode == 1)
            erase_cells(t, t->cur_row, 0, t->cur_col + 1);
        else if (mode == 2)
            erase_cells(t, t->cur_row, 0, t->grid->cols);
        break;
    }
    case 'L':
        if (t->cur_row >= t->top && t->cur_row <= t->bottom)
            dtm_grid_scroll_down(t->grid, t->cur_row, t->bottom, n);
        break;
    case 'M':
        if (t->cur_row >= t->top && t->cur_row <= t->bottom)
            dtm_grid_scroll_up(t->grid, t->cur_row, t->bottom, n);
        break;
    case 'P':
        line_delete(t, t->cur_col, n);
        break;
    case 'X':
        erase_cells(t, t->cur_row, t->cur_col, n);
        break;
    case 'S':
        if (n > t->grid->rows) n = t->grid->rows;
        dtm_grid_scroll_up(t->grid, t->top, t->bottom, n);
        break;
    case 'T':
        if (n > t->grid->rows) n = t->grid->rows;
        dtm_grid_scroll_down(t->grid, t->top, t->bottom, n);
        break;
    case 'd':
        t->cur_row = dtm_clampi(arg(c, 0, 1) - 1, 0, t->grid->rows - 1);
        t->wrap_pending = false;
        break;
    case 'g': {
        int mode = arg(c, 0, 0);
        if (mode == 0 && t->cur_col < t->ntabstops)
            t->tabstops[t->cur_col] = 0;
        else if (mode == 3)
            for (int i = 0; i < t->ntabstops; i++)
                t->tabstops[i] = 0;
        break;
    }
    case 'm':
        do_sgr(t, c);
        break;
    case 'r': {
        int top = arg(c, 0, 1) - 1;
        int bottom = arg(c, 1, t->grid->rows) - 1;
        if (top < 0) top = 0;
        if (bottom >= t->grid->rows) bottom = t->grid->rows - 1;
        if (top < bottom) {
            t->top = top;
            t->bottom = bottom;
            t->cur_row = t->origin ? top : 0;
            t->cur_col = 0;
            t->wrap_pending = false;
        }
        break;
    }
    case 's':
        save_cursor(t);
        break;
    case 'u':
        restore_cursor(t);
        break;
    case 'h':
        set_mode(t, c, true);
        break;
    case 'l':
        set_mode(t, c, false);
        break;
    case 'n': {
        int mode = arg(c, 0, 0);
        char buf[64];
        if (mode == 5) {
            respond(t, "\x1b[0n");
        } else if (mode == 6) {
            int row = t->cur_row + 1;
            int col = t->cur_col + 1;
            if (t->origin)
                row -= t->top;
            snprintf(buf, sizeof buf, "\x1b[%d;%dR", row, col);
            respond(t, buf);
        }
        break;
    }
    case 'c':
        if (c->priv == '>')
            respond(t, "\x1b[>0;1;0c");
        else
            respond(t, "\x1b[?1;2c");
        break;
    case 'q':
        if (c->ninter > 0 && c->inter[0] == ' ') {
            int v = arg(c, 0, 0);
            if (v >= 3 && v <= 4)
                t->cursor_style = 1;
            else if (v >= 5 && v <= 6)
                t->cursor_style = 2;
            else
                t->cursor_style = 0;
        }
        break;
    default:
        break;
    }
}

static void do_esc(void *user, uint8_t final, const char *inter)
{
    DtmTerminal *t = user;

    if (inter[0] == '#') {
        if (final == '8')
            decaln(t);
        return;
    }
    if (inter[0] == '(' || inter[0] == ')' || inter[0] == '*' ||
        inter[0] == '+') {
        if (final == '0')
            t->g0_charset = 1;
        else if (final == 'B')
            t->g0_charset = 0;
        return;
    }

    switch (final) {
    case '7': save_cursor(t); break;
    case '8': restore_cursor(t); break;
    case 'D': linefeed(t); break;
    case 'M': reverse_index(t); break;
    case 'E':
        t->cur_col = 0;
        linefeed(t);
        break;
    case 'H':
        if (t->cur_col < t->ntabstops)
            t->tabstops[t->cur_col] = 1;
        break;
    case 'c': hard_reset(t); break;
    default: break;
    }
}

static void do_osc(void *user, const char *data, size_t len)
{
    DtmTerminal *t = user;
    size_t i = 0;
    unsigned code = 0;
    while (i < len && isdigit((unsigned char)data[i])) {
        if (code < 1000)
            code = code * 10 + (unsigned)(data[i] - '0');
        else
            code = 1000;
        i++;
    }
    if (i >= len || data[i] != ';')
        return;
    if (code == 0 || code == 2 || (code == 1 && t->title[0] == '\0')) {
        const char *title = data + i + 1;
        size_t tl = len - i - 1;
        if (tl >= sizeof t->title)
            tl = sizeof t->title - 1;
        memcpy(t->title, title, tl);
        t->title[tl] = '\0';
        if (t->cb.title)
            t->cb.title(t->cb_user, t->title);
    }
}

static bool tabstops_alloc(DtmTerminal *t, int cols, bool reset)
{
    uint8_t *p = calloc((size_t)cols, 1);
    if (!p)
        return false;
    int old = reset ? 0 : t->ntabstops;
    for (int i = 0; i < cols; i++) {
        if (i < old)
            p[i] = t->tabstops[i];
        else
            p[i] = (i > 0 && i % 8 == 0);
    }
    free(t->tabstops);
    t->tabstops = p;
    t->ntabstops = cols;
    return true;
}

bool dtm_term_init(DtmTerminal *t, int rows, int cols, int scrollback,
                  DtmTermCallbacks cb, void *cb_user)
{
    memset(t, 0, sizeof *t);
    if (rows < 1) rows = 1;
    if (cols < 1) cols = 1;
    t->rows = rows;
    t->cols = cols;
    t->cb = cb;
    t->cb_user = cb_user;

    if (!dtm_grid_init(&t->main, rows, cols, scrollback))
        return false;
    if (!dtm_grid_init(&t->alt, rows, cols, 0)) {
        dtm_grid_free(&t->main);
        return false;
    }
    if (!tabstops_alloc(t, cols, true)) {
        dtm_grid_free(&t->main);
        dtm_grid_free(&t->alt);
        return false;
    }
    t->grid = &t->main;
    t->top = 0;
    t->bottom = rows - 1;
    t->autowrap = true;
    t->cursor_visible = true;

    DtmVtHost host = {
        .user = t,
        .print = do_print,
        .execute = do_execute,
        .csi = do_csi,
        .esc = do_esc,
        .osc = do_osc,
    };
    dtm_vt_init(&t->vt, host);
    return true;
}

void dtm_term_free(DtmTerminal *t)
{
    dtm_grid_free(&t->main);
    dtm_grid_free(&t->alt);
    free(t->tabstops);
    t->tabstops = NULL;
    t->ntabstops = 0;
}

void dtm_term_feed(DtmTerminal *t, const uint8_t *data, size_t n)
{
    dtm_vt_feed(&t->vt, data, n);
}

bool dtm_term_resize(DtmTerminal *t, int rows, int cols)
{
    if (rows < 1) rows = 1;
    if (cols < 1) cols = 1;
    if (rows == t->rows && cols == t->cols)
        return true;

    DtmGrid new_main, new_alt;
    if (!dtm_grid_resize_copy(&t->main, rows, cols, &new_main))
        return false;
    if (!dtm_grid_resize_copy(&t->alt, rows, cols, &new_alt)) {
        dtm_grid_free(&new_main);
        return false;
    }
    int removed_top = t->rows > rows ? t->rows - rows : 0;
    dtm_grid_free(&t->main);
    dtm_grid_free(&t->alt);
    t->main = new_main;
    t->alt = new_alt;
    t->rows = rows;
    t->cols = cols;
    tabstops_alloc(t, cols, false);

    t->top = 0;
    t->bottom = rows - 1;
    t->cur_row = dtm_clampi(t->cur_row - removed_top, 0, rows - 1);
    t->cur_col = dtm_clampi(t->cur_col, 0, cols - 1);
    t->wrap_pending = false;
    int hist = t->grid->history;
    t->view_offset = dtm_clampi(t->view_offset, 0, hist);
    return true;
}

void dtm_term_scroll_view(DtmTerminal *t, int delta)
{
    int hist = t->grid->history;
    t->view_offset = dtm_clampi(t->view_offset + delta, 0, hist);
}

void dtm_term_scroll_to(DtmTerminal *t, int offset)
{
    t->view_offset = dtm_clampi(offset, 0, t->grid->history);
}

void dtm_term_scroll_top(DtmTerminal *t)
{
    t->view_offset = t->grid->history;
}

void dtm_term_scroll_bottom(DtmTerminal *t)
{
    t->view_offset = 0;
}

DtmLine *dtm_term_line(DtmTerminal *t, int row)
{
    return dtm_grid_view_line(t->grid, t->view_offset, row);
}

bool dtm_term_cursor_on(const DtmTerminal *t)
{
    return t->cursor_visible && t->view_offset == 0;
}

int dtm_term_history(const DtmTerminal *t)
{
    return t->grid->history;
}

static bool txt_put(char **buf, size_t *len, size_t *cap, const char *data,
                    size_t n)
{
    if (*len + n + 1 > *cap) {
        size_t newcap = *cap ? *cap : 256;
        while (newcap < *len + n + 1)
            newcap *= 2;
        char *nb = realloc(*buf, newcap);
        if (!nb)
            return false;
        *buf = nb;
        *cap = newcap;
    }
    memcpy(*buf + *len, data, n);
    *len += n;
    (*buf)[*len] = '\0';
    return true;
}

static bool txt_put_cp(char **buf, size_t *len, size_t *cap, uint32_t cp)
{
    char u8[4];
    int n = 0;
    if (cp < 0x80) {
        u8[n++] = (char)cp;
    } else if (cp < 0x800) {
        u8[n++] = (char)(0xC0 | (cp >> 6));
        u8[n++] = (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        u8[n++] = (char)(0xE0 | (cp >> 12));
        u8[n++] = (char)(0x80 | ((cp >> 6) & 0x3F));
        u8[n++] = (char)(0x80 | (cp & 0x3F));
    } else {
        u8[n++] = (char)(0xF0 | (cp >> 18));
        u8[n++] = (char)(0x80 | ((cp >> 12) & 0x3F));
        u8[n++] = (char)(0x80 | ((cp >> 6) & 0x3F));
        u8[n++] = (char)(0x80 | (cp & 0x3F));
    }
    return txt_put(buf, len, cap, u8, (size_t)n);
}

char *dtm_term_text_range(DtmTerminal *t, int row0, int col0, int row1, int col1)
{
    if (row0 > row1) {
        int tr = row0; row0 = row1; row1 = tr;
        int tc = col0; col0 = col1; col1 = tc;
    }
    size_t len = 0, cap = 0;
    char *out = NULL;
    if (!txt_put(&out, &len, &cap, "", 0))
        return NULL;

    for (int logical = row0; logical <= row1; logical++) {
        DtmLine *line = dtm_grid_abs_line(t->grid, logical);
        size_t row_start = len;
        if (line) {
            int c0 = logical == row0 ? col0 : 0;
            int c1 = logical == row1 ? col1 : line->cols - 1;
            if (c0 < 0) c0 = 0;
            if (c1 >= line->cols) c1 = line->cols - 1;
            for (int col = c0; col <= c1; col++) {
                const DtmCell *cell = &line->cells[col];
                if (cell->flags & DTM_ATTR_WIDE_CONT)
                    continue;
                if (cell->cp == 0)
                    continue;
                if (!txt_put_cp(&out, &len, &cap, cell->cp))
                    goto fail;
                if (cell->comb && !txt_put_cp(&out, &len, &cap, cell->comb))
                    goto fail;
            }
        }
        while (len > row_start && out[len - 1] == ' ')
            len--;
        if (logical < row1 && !txt_put(&out, &len, &cap, "\n", 1))
            goto fail;
    }
    out[len] = '\0';
    return out;
fail:
    free(out);
    return NULL;
}

static size_t emit_str(char *out, size_t cap, size_t pos, const char *s)
{
    size_t n = strlen(s);
    if (pos + n > cap)
        n = cap > pos ? cap - pos : 0;
    if (n > 0)
        memcpy(out + pos, s, n);
    return pos + n;
}

static size_t emit_fmt(char *out, size_t cap, size_t pos, const char *fmt, ...)
{
    if (pos >= cap)
        return pos;
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(out + pos, cap - pos, fmt, ap);
    va_end(ap);
    if (n < 0)
        return pos;
    if ((size_t)n >= cap - pos)
        return cap;
    return pos + (size_t)n;
}

static int xterm_mod(uint8_t mods)
{
    int m = 1;
    if (mods & DTM_MOD_SHIFT) m += 1;
    if (mods & DTM_MOD_ALT) m += 2;
    if (mods & DTM_MOD_CTRL) m += 4;
    if (mods & DTM_MOD_SUPER) m += 8;
    return m;
}

static int ctrl_byte(uint32_t key)
{
    if (key >= 'a' && key <= 'z')
        return (int)(key - 'a' + 1);
    if (key >= 'A' && key <= 'Z')
        return (int)(key - 'A' + 1);
    if (key >= '@' && key <= '_')
        return (int)(key - '@');
    if (key == '?')
        return 0x7f;
    if (key == ' ')
        return 0;
    return -1;
}

size_t dtm_term_encode_key(DtmTerminal *t, uint32_t keysym, uint8_t mods,
                          char *out, size_t cap)
{
    if (!out || cap == 0)
        return 0;
    if (mods & DTM_MOD_SUPER)
        return 0;

    switch (keysym) {
    case XKB_KEY_Shift_L:
    case XKB_KEY_Shift_R:
    case XKB_KEY_Control_L:
    case XKB_KEY_Control_R:
    case XKB_KEY_Alt_L:
    case XKB_KEY_Alt_R:
    case XKB_KEY_Meta_L:
    case XKB_KEY_Meta_R:
    case XKB_KEY_Super_L:
    case XKB_KEY_Super_R:
    case XKB_KEY_Hyper_L:
    case XKB_KEY_Hyper_R:
    case XKB_KEY_Caps_Lock:
    case XKB_KEY_Shift_Lock:
    case XKB_KEY_Num_Lock:
    case XKB_KEY_Scroll_Lock:
    case XKB_KEY_ISO_Level3_Shift:
    case XKB_KEY_ISO_Level5_Shift:
    case XKB_KEY_Mode_switch:
        return 0;
    default:
        break;
    }

    size_t pos = 0;
    bool alt = (mods & DTM_MOD_ALT) != 0;
    bool shift = (mods & DTM_MOD_SHIFT) != 0;
    bool ctrl = (mods & DTM_MOD_CTRL) != 0;

    if (alt)
        pos = emit_str(out, cap, pos, "\x1b");

    switch (keysym) {
    case XKB_KEY_Return:
    case XKB_KEY_KP_Enter:
        return emit_str(out, cap, pos, "\r");
    case XKB_KEY_Tab:
        if (shift)
            return emit_str(out, cap, pos, "\x1b[Z");
        return emit_str(out, cap, pos, "\t");
    case XKB_KEY_ISO_Left_Tab:
        return emit_str(out, cap, pos, "\x1b[Z");
    case XKB_KEY_BackSpace:
        if (ctrl)
            return emit_str(out, cap, pos, "\x08");
        return emit_str(out, cap, pos, "\x7f");
    case XKB_KEY_Escape:
        return emit_str(out, cap, pos, "\x1b");
    case XKB_KEY_Up:
    case XKB_KEY_Down:
    case XKB_KEY_Right:
    case XKB_KEY_Left: {
        char f = keysym == XKB_KEY_Up ? 'A' :
                 keysym == XKB_KEY_Down ? 'B' :
                 keysym == XKB_KEY_Right ? 'C' : 'D';
        if (xterm_mod(mods) > 1)
            return emit_fmt(out, cap, pos, "\x1b[1;%d%c", xterm_mod(mods), f);
        if (t->app_cursor_keys)
            return emit_fmt(out, cap, pos, "\x1bO%c", f);
        return emit_fmt(out, cap, pos, "\x1b[%c", f);
    }
    case XKB_KEY_Home:
    case XKB_KEY_End: {
        char f = keysym == XKB_KEY_Home ? 'H' : 'F';
        if (xterm_mod(mods) > 1)
            return emit_fmt(out, cap, pos, "\x1b[1;%d%c", xterm_mod(mods), f);
        if (t->app_cursor_keys)
            return emit_fmt(out, cap, pos, "\x1bO%c", f);
        return emit_fmt(out, cap, pos, "\x1b[%c", f);
    }
    case XKB_KEY_Insert:
    case XKB_KEY_Delete:
    case XKB_KEY_Prior:
    case XKB_KEY_Next: {
        int code = keysym == XKB_KEY_Insert ? 2 :
                   keysym == XKB_KEY_Delete ? 3 :
                   keysym == XKB_KEY_Prior ? 5 : 6;
        if (xterm_mod(mods) > 1)
            return emit_fmt(out, cap, pos, "\x1b[%d;%d~", code, xterm_mod(mods));
        return emit_fmt(out, cap, pos, "\x1b[%d~", code);
    }
    case XKB_KEY_F1:
    case XKB_KEY_F2:
    case XKB_KEY_F3:
    case XKB_KEY_F4: {
        char f = keysym == XKB_KEY_F1 ? 'P' :
                 keysym == XKB_KEY_F2 ? 'Q' :
                 keysym == XKB_KEY_F3 ? 'R' : 'S';
        if (xterm_mod(mods) > 1)
            return emit_fmt(out, cap, pos, "\x1b[1;%d%c", xterm_mod(mods), f);
        return emit_fmt(out, cap, pos, "\x1bO%c", f);
    }
    case XKB_KEY_F5: case XKB_KEY_F6: case XKB_KEY_F7: case XKB_KEY_F8:
    case XKB_KEY_F9: case XKB_KEY_F10: case XKB_KEY_F11: case XKB_KEY_F12: {
        static const int codes[] = {15, 17, 18, 19, 20, 21, 23, 24};
        int idx = (int)(keysym - XKB_KEY_F5);
        if (idx < 0 || idx >= (int)DTM_ARRAY_LEN(codes))
            return pos;
        if (xterm_mod(mods) > 1)
            return emit_fmt(out, cap, pos, "\x1b[%d;%d~", codes[idx],
                            xterm_mod(mods));
        return emit_fmt(out, cap, pos, "\x1b[%d~", codes[idx]);
    }
    default:
        break;
    }

    if (ctrl) {
        int cb = ctrl_byte(keysym);
        if (cb >= 0) {
            if (pos + 1 <= cap)
                out[pos++] = (char)cb;
            return pos;
        }
    }

    if (keysym >= 0x20 && keysym <= 0x7e) {
        if (pos + 1 <= cap)
            out[pos++] = (char)keysym;
        return pos;
    }

    if (keysym >= 0x100 && keysym <= 0x10FFFF) {
        char u8[4];
        int n = 0;
        uint32_t cp = keysym;
        if (cp < 0x800) {
            u8[n++] = (char)(0xC0 | (cp >> 6));
            u8[n++] = (char)(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            u8[n++] = (char)(0xE0 | (cp >> 12));
            u8[n++] = (char)(0x80 | ((cp >> 6) & 0x3F));
            u8[n++] = (char)(0x80 | (cp & 0x3F));
        } else {
            u8[n++] = (char)(0xF0 | (cp >> 18));
            u8[n++] = (char)(0x80 | ((cp >> 12) & 0x3F));
            u8[n++] = (char)(0x80 | ((cp >> 6) & 0x3F));
            u8[n++] = (char)(0x80 | (cp & 0x3F));
        }
        for (int i = 0; i < n && pos < cap; i++)
            out[pos++] = u8[i];
    }
    return pos;
}

size_t dtm_term_encode_mouse(DtmTerminal *t, int button, int col, int row,
                            bool press, bool motion, uint8_t mods,
                            char *out, size_t cap)
{
    if (!out || cap == 0 || t->mouse_mode == 0)
        return 0;
    if (!motion && t->mouse_mode == 1 && !press)
        return 0;

    int cb = button;
    if (motion)
        cb += 32;
    if (mods & DTM_MOD_SHIFT) cb += 4;
    if (mods & DTM_MOD_ALT) cb += 8;
    if (mods & DTM_MOD_CTRL) cb += 16;

    if (t->mouse_sgr) {
        if (cap < 32)
            return 0;
        int n = snprintf(out, cap, "\x1b[<%d;%d;%d%c", cb, col + 1, row + 1,
                         press ? 'M' : 'm');
        return n > 0 ? (size_t)n : 0;
    }

    if (cap < 6)
        return 0;
    if (!press)
        cb = 3;
    int x = col + 1 + 32;
    int y = row + 1 + 32;
    out[0] = '\x1b';
    out[1] = '[';
    out[2] = 'M';
    out[3] = (char)(32 + cb);
    out[4] = (char)(x > 255 ? 255 : x);
    out[5] = (char)(y > 255 ? 255 : y);
    return 6;
}
