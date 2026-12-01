#include "cterm/grid.h"

static int ring_idx(const CtGrid *g, int logical)
{
    int idx = (g->start + logical) % g->cap;
    if (idx < 0)
        idx += g->cap;
    return idx;
}

static bool line_alloc(CtLine *line, int cols)
{
    line->cells = malloc((size_t)cols * sizeof *line->cells);
    line->cols = cols;
    if (!line->cells)
        return false;
    ct_grid_blank_line(line, CT_COLOR_DEFAULT, CT_COLOR_DEFAULT, 0);
    return true;
}

static void copy_line(CtLine *dst, const CtLine *src)
{
    int n = dst->cols < src->cols ? dst->cols : src->cols;
    ct_grid_blank_line(dst, CT_COLOR_DEFAULT, CT_COLOR_DEFAULT, 0);
    if (n > 0)
        memcpy(dst->cells, src->cells, (size_t)n * sizeof *src->cells);
}

void ct_grid_blank_line(CtLine *line, uint32_t fg, uint32_t bg, uint16_t flags)
{
    for (int i = 0; i < line->cols; i++) {
        line->cells[i].cp = ' ';
        line->cells[i].comb = 0;
        line->cells[i].fg = fg;
        line->cells[i].bg = bg;
        line->cells[i].flags = flags;
    }
}

bool ct_grid_init(CtGrid *g, int rows, int cols, int scrollback)
{
    memset(g, 0, sizeof *g);
    if (rows < 1) rows = 1;
    if (cols < 1) cols = 1;
    if (scrollback < 0) scrollback = 0;
    if (scrollback > 200000) scrollback = 200000;

    int spare = scrollback < 256 ? scrollback : 256;
    int cap = rows + spare;
    CtLine *lines = calloc((size_t)cap, sizeof *lines);
    if (!lines)
        return false;
    for (int i = 0; i < cap; i++) {
        if (!line_alloc(&lines[i], cols)) {
            for (int j = 0; j < i; j++)
                free(lines[j].cells);
            free(lines);
            return false;
        }
    }
    g->lines = lines;
    g->cap = cap;
    g->rows = rows;
    g->cols = cols;
    g->scrollback = scrollback;
    g->start = 0;
    g->history = 0;
    return true;
}

void ct_grid_free(CtGrid *g)
{
    if (g->lines) {
        for (int i = 0; i < g->cap; i++)
            free(g->lines[i].cells);
        free(g->lines);
    }
    memset(g, 0, sizeof *g);
}

bool ct_grid_resize_copy(const CtGrid *src, int rows, int cols, CtGrid *out)
{
    memset(out, 0, sizeof *out);
    if (!src)
        return false;
    if (rows < 1) rows = 1;
    if (cols < 1) cols = 1;

    int keep_rows = src->rows < rows ? src->rows : rows;
    int removed_top = src->rows - keep_rows;
    int total_hist = src->history + removed_top;
    int keep_hist = total_hist;
    if (keep_hist > src->scrollback)
        keep_hist = src->scrollback;
    if (keep_hist < 0)
        keep_hist = 0;
    int drop_oldest = total_hist - keep_hist;

    int spare = src->scrollback < 256 ? src->scrollback : 256;
    int cap = rows + keep_hist;
    if (cap < rows + spare)
        cap = rows + spare;
    if (cap > rows + src->scrollback)
        cap = rows + src->scrollback;
    if (cap < rows + keep_hist)
        cap = rows + keep_hist;

    CtLine *lines = calloc((size_t)cap, sizeof *lines);
    if (!lines)
        return false;
    for (int i = 0; i < cap; i++) {
        if (!line_alloc(&lines[i], cols)) {
            for (int j = 0; j < i; j++)
                free(lines[j].cells);
            free(lines);
            return false;
        }
    }

    for (int i = 0; i < keep_hist; i++) {
        int logical = i + drop_oldest - src->history;
        CtLine *line_src = &src->lines[ring_idx(src, logical)];
        copy_line(&lines[i], line_src);
    }
    for (int r = 0; r < keep_rows; r++) {
        int logical = removed_top + r;
        CtLine *line_src = &src->lines[ring_idx(src, logical)];
        copy_line(&lines[keep_hist + r], line_src);
    }

    out->lines = lines;
    out->cap = cap;
    out->rows = rows;
    out->cols = cols;
    out->scrollback = src->scrollback;
    out->start = keep_hist;
    out->history = keep_hist;
    return true;
}

bool ct_grid_resize(CtGrid *g, int rows, int cols)
{
    if (!g)
        return false;
    if (rows == g->rows && cols == g->cols)
        return true;
    CtGrid tmp;
    if (!ct_grid_resize_copy(g, rows, cols, &tmp))
        return false;
    ct_grid_free(g);
    *g = tmp;
    return true;
}

CtLine *ct_grid_visible_line(CtGrid *g, int row)
{
    if (row < 0 || row >= g->rows)
        return NULL;
    return &g->lines[(g->start + row) % g->cap];
}

CtLine *ct_grid_abs_line(CtGrid *g, int logical)
{
    if (logical < -g->history || logical >= g->rows)
        return NULL;
    return &g->lines[ring_idx(g, logical)];
}

CtLine *ct_grid_view_line(CtGrid *g, int view_offset, int row)
{
    if (row < 0 || row >= g->rows)
        return NULL;
    if (view_offset < 0)
        view_offset = 0;
    if (view_offset > g->history)
        view_offset = g->history;
    return ct_grid_abs_line(g, row - view_offset);
}

int ct_grid_history(const CtGrid *g)
{
    return g->history;
}

void ct_grid_clear(CtGrid *g)
{
    for (int r = 0; r < g->rows; r++)
        ct_grid_blank_line(ct_grid_visible_line(g, r),
                           CT_COLOR_DEFAULT, CT_COLOR_DEFAULT, 0);
}

void ct_grid_clear_scrollback(CtGrid *g)
{
    g->history = 0;
}

void ct_grid_reset(CtGrid *g)
{
    g->start = 0;
    g->history = 0;
    for (int i = 0; i < g->cap; i++)
        ct_grid_blank_line(&g->lines[i], CT_COLOR_DEFAULT,
                           CT_COLOR_DEFAULT, 0);
}

static bool grid_grow(CtGrid *g, int new_cap)
{
    if (!g || new_cap <= g->cap)
        return true;
    int max_cap = g->rows + g->scrollback;
    if (new_cap > max_cap)
        new_cap = max_cap;
    if (new_cap <= g->cap || new_cap < g->rows + g->history)
        return false;

    CtLine *lines = calloc((size_t)new_cap, sizeof *lines);
    if (!lines)
        return false;
    for (int i = 0; i < new_cap; i++) {
        if (!line_alloc(&lines[i], g->cols)) {
            for (int j = 0; j < i; j++)
                free(lines[j].cells);
            free(lines);
            return false;
        }
    }
    for (int i = 0; i < g->history; i++) {
        CtLine *src = &g->lines[ring_idx(g, i - g->history)];
        copy_line(&lines[i], src);
    }
    for (int r = 0; r < g->rows; r++) {
        CtLine *src = &g->lines[ring_idx(g, r)];
        copy_line(&lines[g->history + r], src);
    }
    for (int i = 0; i < g->cap; i++)
        free(g->lines[i].cells);
    free(g->lines);
    g->lines = lines;
    g->cap = new_cap;
    g->start = g->history;
    return true;
}

static void grid_reserve_history(CtGrid *g)
{
    if (!g || g->history >= g->scrollback)
        return;
    if (g->history < g->cap - g->rows)
        return;
    int max_cap = g->rows + g->scrollback;
    int new_cap = g->cap < g->rows + 1024 ? g->cap * 2 : g->cap + 1024;
    if (new_cap > max_cap)
        new_cap = max_cap;
    if (new_cap < g->rows + g->history + 1)
        new_cap = g->rows + g->history + 1;
    if (new_cap > max_cap)
        new_cap = max_cap;
    grid_grow(g, new_cap);
}

void ct_grid_scroll_up(CtGrid *g, int top, int bottom, int n)
{
    if (top < 0) top = 0;
    if (bottom >= g->rows) bottom = g->rows - 1;
    if (top > bottom || n <= 0)
        return;

    if (top == 0 && bottom == g->rows - 1) {
        for (int k = 0; k < n; k++) {
            grid_reserve_history(g);
            g->start = (g->start + 1) % g->cap;
            if (g->history < g->scrollback)
                g->history++;
            int bottom_idx = (g->start + g->rows - 1) % g->cap;
            ct_grid_blank_line(&g->lines[bottom_idx],
                               CT_COLOR_DEFAULT, CT_COLOR_DEFAULT, 0);
        }
        return;
    }

    int count = bottom - top + 1;
    if (n > count)
        n = count;
    for (int k = 0; k < n; k++) {
        for (int r = top; r < bottom; r++) {
            CtLine *dst = &g->lines[(g->start + r) % g->cap];
            CtLine *src = &g->lines[(g->start + r + 1) % g->cap];
            copy_line(dst, src);
        }
        CtLine *last = &g->lines[(g->start + bottom) % g->cap];
        ct_grid_blank_line(last, CT_COLOR_DEFAULT, CT_COLOR_DEFAULT, 0);
    }
}

void ct_grid_scroll_down(CtGrid *g, int top, int bottom, int n)
{
    if (top < 0) top = 0;
    if (bottom >= g->rows) bottom = g->rows - 1;
    if (top > bottom || n <= 0)
        return;

    int count = bottom - top + 1;
    if (n > count)
        n = count;
    for (int k = 0; k < n; k++) {
        for (int r = bottom; r > top; r--) {
            CtLine *dst = &g->lines[(g->start + r) % g->cap];
            CtLine *src = &g->lines[(g->start + r - 1) % g->cap];
            copy_line(dst, src);
        }
        CtLine *first = &g->lines[(g->start + top) % g->cap];
        ct_grid_blank_line(first, CT_COLOR_DEFAULT, CT_COLOR_DEFAULT, 0);
    }
}
