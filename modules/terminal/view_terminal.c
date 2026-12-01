#include "cterm/pane.h"

#include "cterm/pty.h"
#include "cterm/terminal.h"

#include <ctype.h>
#include <xkbcommon/xkbcommon-keysyms.h>

typedef struct {
    CtViewHost *host;
    CtTerminal *term;
    CtPty *pty;
    int cols, rows;
    CtRect content;
    int cell_w, cell_h;
    bool sel_active;
    bool sel_dragging;
    int sel_arow, sel_acol;
    int sel_crow, sel_ccol;
    bool dead;
} TermView;

static void tv_write(void *user, const char *data, size_t len)
{
    TermView *v = user;
    if (v->pty)
        ct_pty_write(v->pty, data, len);
}

static void tv_on_title(void *user, const char *title)
{
    TermView *v = user;
    if (v->host->title)
        v->host->title(v->host->user, title);
}

static void tv_bell(void *user)
{
    TermView *v = user;
    if (v->host->bell)
        v->host->bell(v->host->user);
}

static void tv_redraw(TermView *v)
{
    if (v->host->redraw)
        v->host->redraw(v->host->user);
}

static bool tv_cell(TermView *v, int x, int y, int *row, int *col)
{
    if (!v->term || v->cell_w <= 0 || v->cell_h <= 0)
        return false;
    CtRect c = v->content;
    if (!ct_rect_contains(c, (float)x, (float)y))
        return false;
    int r = (int)((float)(y - c.y) / (float)v->cell_h);
    int q = (int)((float)(x - c.x) / (float)v->cell_w);
    if (q < 0) q = 0;
    if (r < 0) r = 0;
    if (q >= v->term->cols) q = v->term->cols - 1;
    if (r >= v->term->rows) r = v->term->rows - 1;
    *row = r;
    *col = q;
    return true;
}

static void sel_range(const TermView *v, int *r0, int *c0, int *r1, int *c1)
{
    int ar = v->sel_arow, ac = v->sel_acol;
    int cr = v->sel_crow, cc = v->sel_ccol;
    if (ar < cr || (ar == cr && ac <= cc)) {
        *r0 = ar; *c0 = ac; *r1 = cr; *c1 = cc;
    } else {
        *r0 = cr; *c0 = cc; *r1 = ar; *c1 = ac;
    }
}

static bool sel_contains(const TermView *v, int logical_row, int col)
{
    int r0, c0, r1, c1;
    sel_range(v, &r0, &c0, &r1, &c1);
    if (logical_row < r0 || logical_row > r1)
        return false;
    if (r0 == r1)
        return col >= c0 && col <= c1;
    if (logical_row == r0)
        return col >= c0;
    if (logical_row == r1)
        return col <= c1;
    return true;
}

static void tv_destroy(CtPaneView *view)
{
    TermView *v = view->impl;
    if (!v)
        return;
    if (v->pty)
        ct_pty_close(v->pty);
    if (v->term) {
        ct_term_free(v->term);
        free(v->term);
    }
    free(v);
    free(view);
}

static void tv_layout(CtPaneView *view, CtRect content, int cell_w,
                      int cell_h)
{
    TermView *v = view->impl;
    v->content = content;
    if (cell_w < 1) cell_w = 1;
    if (cell_h < 1) cell_h = 1;
    v->cell_w = cell_w;
    v->cell_h = cell_h;
    int cols = (int)(content.w / (float)cell_w);
    int rows = (int)(content.h / (float)cell_h);
    if (cols < 1) cols = 1;
    if (rows < 1) rows = 1;
    if (cols == v->cols && rows == v->rows)
        return;
    v->cols = cols;
    v->rows = rows;
    if (v->term)
        ct_term_resize(v->term, rows, cols);
    if (v->pty)
        ct_pty_resize(v->pty, rows, cols, cols * cell_w, rows * cell_h);
}

static void tv_render(CtPaneView *view, CtScene *scene, const CtConfig *cfg,
                      bool focused)
{
    (void)focused;
    TermView *v = view->impl;
    CtTerminal *t = v->term;
    if (!t)
        return;
    ct_scene_clip(scene, v->content);


    for (int row = 0; row < t->rows; row++) {
        CtLine *line = ct_term_line(t, row);
        if (!line)
            continue;
        float y = v->content.y + (float)row * (float)v->cell_h;
        int maxcol = line->cols < t->cols ? line->cols : t->cols;
        for (int col = 0; col < maxcol; col++) {
            const CtCell *c = &line->cells[col];
            if (c->flags & CT_ATTR_WIDE_CONT)
                continue;

            CtColor fg = ct_config_resolve_color(cfg, c->fg, cfg->fg);
            CtColor bg = ct_config_resolve_color(cfg, c->bg, cfg->bg);
            if (c->flags & CT_ATTR_REVERSE) {
                CtColor tmp = fg;
                fg = bg;
                bg = tmp;
            }
            if (c->flags & CT_ATTR_DIM)
                fg = ct_color_mul(fg, 0.62f);
            if (c->flags & CT_ATTR_HIDDEN)
                fg.a = 0;

            bool wide = (c->flags & CT_ATTR_WIDE) != 0;
            float cw = (float)v->cell_w * (wide ? 2.0f : 1.0f);
            float x = v->content.x + (float)col * (float)v->cell_w;
            CtRect cell_rect = {x, y, cw, (float)v->cell_h};

            bool needs_bg = c->bg != CT_COLOR_DEFAULT ||
                            (c->flags & CT_ATTR_REVERSE);
            if (needs_bg)
                ct_scene_rect(scene, cell_rect, bg);

            int logical = row - t->view_offset;
            if (v->sel_active && sel_contains(v, logical, col))
                ct_scene_rect(scene, cell_rect, cfg->selection);

            if (c->cp != ' ' && c->cp != 0 && fg.a > 0) {
                ct_scene_glyph(scene, cell_rect, c->cp, fg,
                               (c->flags & CT_ATTR_BOLD) != 0,
                               (c->flags & CT_ATTR_ITALIC) != 0, 0.0f, NULL);
                if (c->comb)
                    ct_scene_glyph(scene, cell_rect, c->comb, fg, false, false,
                                   0.0f, NULL);
            }

            if (c->flags & CT_ATTR_UNDERLINE) {
                float yy = y + (float)v->cell_h - 3.0f;
                ct_scene_rect(scene, (CtRect){x, yy, cw, 1.0f}, fg);
            }
            if (c->flags & CT_ATTR_STRIKE) {
                float yy = y + (float)v->cell_h * 0.5f;
                ct_scene_rect(scene, (CtRect){x, yy, cw, 1.0f}, fg);
            }
        }
    }

    ct_scene_clip(scene, (CtRect){0.0f, 0.0f, (float)scene->width,
                                  (float)scene->height});
}

static bool tv_key(CtPaneView *view, uint32_t keysym, uint8_t mods,
                   bool pressed, bool repeat)
{
    (void)repeat;
    TermView *v = view->impl;
    if (!pressed || !v->term)
        return false;

    bool plain = ((keysym >= 0x20 && keysym <= 0x7e) ||
                  (keysym >= 0xa0 && keysym <= 0xff)) &&
                 !(mods & (CT_MOD_CTRL | CT_MOD_ALT | CT_MOD_SUPER));
    if (plain)
        return false;

    char buf[64];
    size_t n = ct_term_encode_key(v->term, keysym, mods, buf, sizeof buf);
    if (n == 0)
        return false;
    v->sel_active = false;
    if (v->pty)
        ct_pty_write(v->pty, buf, n);
    ct_term_scroll_bottom(v->term);
    tv_redraw(v);
    return true;
}

static void tv_text(CtPaneView *view, const char *utf8)
{
    TermView *v = view->impl;
    if (!v->term || !utf8)
        return;
    v->sel_active = false;
    if (v->pty)
        ct_pty_write(v->pty, utf8, strlen(utf8));
    ct_term_scroll_bottom(v->term);
    tv_redraw(v);
}

static void tv_paste(CtPaneView *view, const char *utf8)
{
    TermView *v = view->impl;
    if (!v->term || !utf8)
        return;
    v->sel_active = false;
    if (!v->pty)
        return;
    if (v->term->bracketed_paste) {
        ct_pty_write(v->pty, "\x1b[200~", 6);
        ct_pty_write(v->pty, utf8, strlen(utf8));
        ct_pty_write(v->pty, "\x1b[201~", 6);
    } else {
        ct_pty_write(v->pty, utf8, strlen(utf8));
    }
    tv_redraw(v);
}

static bool cell_is_word(const CtCell *c)
{
    if (c->flags & CT_ATTR_WIDE_CONT)
        return true;
    uint32_t cp = c->cp;
    if (cp == ' ' || cp == '\t' || cp == 0)
        return false;
    if (cp < 0x80)
        return isalnum((int)cp) || cp == '_';
    return true;
}

static void tv_select_word(TermView *v, int row, int col)
{
    CtTerminal *t = v->term;
    int logical = row - t->view_offset;
    CtLine *line = ct_grid_abs_line(t->grid, logical);
    if (!line)
        return;
    if (col >= line->cols) col = line->cols - 1;
    if (col < 0) col = 0;
    if (line->cells[col].flags & CT_ATTR_WIDE_CONT && col > 0)
        col--;
    bool word = cell_is_word(&line->cells[col]);
    int a = col, b = col;
    while (a > 0 && cell_is_word(&line->cells[a - 1]) == word)
        a--;
    while (b + 1 < line->cols && cell_is_word(&line->cells[b + 1]) == word)
        b++;
    v->sel_active = true;
    v->sel_dragging = false;
    v->sel_arow = v->sel_crow = logical;
    v->sel_acol = a;
    v->sel_ccol = b;
    tv_redraw(v);
}

static void tv_select_line(TermView *v, int row)
{
    CtTerminal *t = v->term;
    int logical = row - t->view_offset;
    CtLine *line = ct_grid_abs_line(t->grid, logical);
    if (!line)
        return;
    v->sel_active = true;
    v->sel_dragging = false;
    v->sel_arow = v->sel_crow = logical;
    v->sel_acol = 0;
    v->sel_ccol = line->cols - 1;
    tv_redraw(v);
}

static void tv_mouse(CtPaneView *view, CtMouseAction action, int button,
                     int x, int y, uint8_t mods, int clicks)
{
    TermView *v = view->impl;
    CtTerminal *t = v->term;
    if (!t)
        return;
    int row, col;
    if (!tv_cell(v, x, y, &row, &col)) {
        if (action == CT_MOUSE_RELEASE)
            v->sel_dragging = false;
        return;
    }

    if (action == CT_MOUSE_PRESS) {
        /* st-style middle-click paste. */
        if (button == 2 && v->pty && v->host->clipboard_get) {
            size_t cap = 1u << 20;
            char *buf = malloc(cap);
            if (buf) {
                if (v->host->clipboard_get(v->host->user, buf, cap)) {
                    if (t->bracketed_paste) {
                        ct_pty_write(v->pty, "\x1b[200~", 6);
                        ct_pty_write(v->pty, buf, strlen(buf));
                        ct_pty_write(v->pty, "\x1b[201~", 6);
                    } else {
                        ct_pty_write(v->pty, buf, strlen(buf));
                    }
                    ct_term_scroll_bottom(t);
                    tv_redraw(v);
                }
                free(buf);
            }
            return;
        }
        bool force_sel = (mods & CT_MOD_SHIFT) != 0;
        if (button == 1 && (t->mouse_mode == 0 || force_sel)) {
            if (clicks >= 3) {
                tv_select_line(v, row);
                return;
            }
            if (clicks == 2) {
                tv_select_word(v, row, col);
                return;
            }
            v->sel_active = true;
            v->sel_dragging = true;
            v->sel_arow = v->sel_crow = row - t->view_offset;
            v->sel_acol = v->sel_ccol = col;
            tv_redraw(v);
        } else if (t->mouse_mode > 0 && v->pty && button >= 1 &&
                   button <= 3) {
            int btn = button == 1 ? 0 : button == 2 ? 1 : 2;
            char buf[48];
            size_t n = ct_term_encode_mouse(t, btn, col, row, true, false,
                                            mods, buf, sizeof buf);
            if (n)
                ct_pty_write(v->pty, buf, n);
        }
        return;
    }

    if (action == CT_MOUSE_RELEASE) {
        if (v->sel_dragging) {
            v->sel_dragging = false;
            if (v->sel_arow == v->sel_crow && v->sel_acol == v->sel_ccol)
                v->sel_active = false;
            tv_redraw(v);
        } else if (t->mouse_mode > 0 && v->pty && button >= 1 &&
                   button <= 3) {
            int btn = button == 1 ? 0 : button == 2 ? 1 : 2;
            char buf[48];
            size_t n = ct_term_encode_mouse(t, btn, col, row, false, false,
                                            mods, buf, sizeof buf);
            if (n)
                ct_pty_write(v->pty, buf, n);
        }
        return;
    }

    if (action == CT_MOUSE_MOVE) {
        if (v->sel_dragging) {
            v->sel_crow = row - t->view_offset;
            v->sel_ccol = col;
            tv_redraw(v);
        }
    }
}

static void tv_scroll(CtPaneView *view, int lines, int x, int y)
{
    TermView *v = view->impl;
    CtTerminal *t = v->term;
    if (!t)
        return;
    if (t->mouse_mode > 0 && v->pty) {
        int row, col;
        if (!tv_cell(v, x, y, &row, &col))
            return;
        int btn = lines > 0 ? 64 : 65;
        char buf[48];
        size_t n = ct_term_encode_mouse(t, btn, col, row, true, false, 0,
                                        buf, sizeof buf);
        if (n)
            ct_pty_write(v->pty, buf, n);
    } else {
        ct_term_scroll_view(t, lines);
        tv_redraw(v);
    }
}

static bool tv_cursor_info(CtPaneView *view, int *row, int *col, int *style,
                           bool *visible)
{
    TermView *v = view->impl;
    if (!v->term)
        return false;
    *row = v->term->cur_row;
    *col = v->term->cur_col;
    *style = v->term->cursor_style;
    *visible = ct_term_cursor_on(v->term);
    return true;
}

static char *tv_selection(CtPaneView *view)
{
    TermView *v = view->impl;
    if (!v->term || !v->sel_active)
        return NULL;
    int r0, c0, r1, c1;
    sel_range(v, &r0, &c0, &r1, &c1);
    return ct_term_text_range(v->term, r0, c0, r1, c1);
}

static const char *tv_get_title(CtPaneView *view)
{
    TermView *v = view->impl;
    return v->term ? v->term->title : "";
}

static int tv_fd(CtPaneView *view)
{
    TermView *v = view->impl;
    return v->pty ? ct_pty_fd(v->pty) : -1;
}

static void tv_pump(CtPaneView *view)
{
    TermView *v = view->impl;
    if (!v->pty)
        return;
    char buf[16384];
    bool got = false;
    /* Bounded drain: a process flooding its pty must not starve input
     * handling or other panes (the remainder is read next iteration). */
    for (int i = 0; i < 64; i++) {
        ssize_t r = ct_pty_read(v->pty, buf, sizeof buf);
        if (r > 0) {
            ct_term_feed(v->term, (const uint8_t *)buf, (size_t)r);
            got = true;
            continue;
        }
        break;
    }
    if (ct_pty_eof(v->pty))
        v->dead = true;
    if (got) {
        if (v->host->activity)
            v->host->activity(v->host->user);
        tv_redraw(v);
    }
}

static void tv_flush(CtPaneView *view)
{
    TermView *v = view->impl;
    if (v->pty)
        ct_pty_flush(v->pty);
}

static bool tv_dead(CtPaneView *view)
{
    TermView *v = view->impl;
    return v->dead;
}

static const CtViewVtbl k_terminal_vtbl = {
    .type = "terminal",
    .destroy = tv_destroy,
    .layout = tv_layout,
    .render = tv_render,
    .key = tv_key,
    .text = tv_text,
    .paste = tv_paste,
    .mouse = tv_mouse,
    .scroll = tv_scroll,
    .cursor_info = tv_cursor_info,
    .selection = tv_selection,
    .title = tv_get_title,
    .fd = tv_fd,
    .pump = tv_pump,
    .flush = tv_flush,
    .dead = tv_dead,
};

CtPaneView *ct_view_terminal_new(CtViewHost *host, const char *arg,
                                 const CtConfig *cfg, char *err, size_t errsz)
{
    TermView *v = calloc(1, sizeof *v);
    CtPaneView *view = calloc(1, sizeof *view);
    CtTerminal *term = calloc(1, sizeof *term);
    if (!v || !view || !term) {
        free(v);
        free(view);
        free(term);
        snprintf(err, errsz, "out of memory");
        return NULL;
    }

    v->host = host;
    view->vt = &k_terminal_vtbl;
    view->impl = v;
    view->host = host;

    CtTermCallbacks cb = {
        .title = tv_on_title,
        .bell = tv_bell,
        .write = tv_write,
    };
    if (!ct_term_init(term, 24, 80, cfg->scrollback, cb, v)) {
        free(v);
        free(view);
        free(term);
        snprintf(err, errsz, "cannot initialize terminal");
        return NULL;
    }
    v->term = term;
    v->cols = 80;
    v->rows = 24;

    const char *shell = (arg && *arg) ? arg : cfg->shell;
    char perr[256] = {0};
    v->pty = ct_pty_spawn(shell, cfg->term, 24, 80, 80 * 8, 24 * 16,
                          perr, sizeof perr);
    if (!v->pty) {
        char msg[512];
        snprintf(msg, sizeof msg, "\r\ncterm: %s\r\n", perr);
        ct_term_feed(term, (const uint8_t *)msg, strlen(msg));
    }
    return view;
}
