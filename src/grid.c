#include "dtm/grid.h"

static int ring_idx(const DtmGrid *g, int logical)
{
    int idx = (g->start + logical) % g->cap;
    if (idx < 0)
        idx += g->cap;
    return idx;
}

static bool line_alloc(DtmLine *line, int cols)
{
    line->cells = malloc((size_t)cols * sizeof *line->cells);
    line->cols = cols;
    if (!line->cells)
        return false;
    dtm_grid_blank_line(line, DTM_COLOR_DEFAULT, DTM_COLOR_DEFAULT, 0);
    return true;
}

static void copy_line(DtmLine *dst, const DtmLine *src)
{
    int n = dst->cols < src->cols ? dst->cols : src->cols;
    dtm_grid_blank_line(dst, DTM_COLOR_DEFAULT, DTM_COLOR_DEFAULT, 0);
    if (n > 0)
        memcpy(dst->cells, src->cells, (size_t)n * sizeof *src->cells);
}

void dtm_grid_blank_line(DtmLine *line, uint32_t fg, uint32_t bg, uint16_t flags)
{
    for (int i = 0; i < line->cols; i++) {
        line->cells[i].cp = ' ';
        line->cells[i].comb = 0;
        line->cells[i].fg = fg;
        line->cells[i].bg = bg;
        line->cells[i].flags = flags;
    }
}

bool dtm_grid_init(DtmGrid *g, int rows, int cols, int scrollback)
{
    memset(g, 0, sizeof *g);
    if (rows < 1) rows = 1;
    if (cols < 1) cols = 1;
    if (scrollback < 0) scrollback = 0;
    if (scrollback > 200000) scrollback = 200000;

    int spare = scrollback < 256 ? scrollback : 256;
    int cap = rows + spare;
    DtmLine *lines = calloc((size_t)cap, sizeof *lines);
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

void dtm_grid_free(DtmGrid *g)
{
    if (g->lines) {
        for (int i = 0; i < g->cap; i++)
            free(g->lines[i].cells);
        free(g->lines);
    }
    memset(g, 0, sizeof *g);
}

bool dtm_grid_resize_copy(const DtmGrid *src, int rows, int cols, DtmGrid *out)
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

    DtmLine *lines = calloc((size_t)cap, sizeof *lines);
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
        DtmLine *line_src = &src->lines[ring_idx(src, logical)];
        copy_line(&lines[i], line_src);
    }
    for (int r = 0; r < keep_rows; r++) {
        int logical = removed_top + r;
        DtmLine *line_src = &src->lines[ring_idx(src, logical)];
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

bool dtm_grid_resize(DtmGrid *g, int rows, int cols)
{
    if (!g)
        return false;
    if (rows == g->rows && cols == g->cols)
        return true;
    DtmGrid tmp;
    if (!dtm_grid_resize_copy(g, rows, cols, &tmp))
        return false;
    dtm_grid_free(g);
    *g = tmp;
    return true;
}

DtmLine *dtm_grid_visible_line(DtmGrid *g, int row)
{
    if (row < 0 || row >= g->rows)
        return NULL;
    return &g->lines[(g->start + row) % g->cap];
}

DtmLine *dtm_grid_abs_line(DtmGrid *g, int logical)
{
    if (logical < -g->history || logical >= g->rows)
        return NULL;
    return &g->lines[ring_idx(g, logical)];
}

DtmLine *dtm_grid_view_line(DtmGrid *g, int view_offset, int row)
{
    if (row < 0 || row >= g->rows)
        return NULL;
    if (view_offset < 0)
        view_offset = 0;
    if (view_offset > g->history)
        view_offset = g->history;
    return dtm_grid_abs_line(g, row - view_offset);
}

int dtm_grid_history(const DtmGrid *g)
{
    return g->history;
}

void dtm_grid_clear(DtmGrid *g)
{
    for (int r = 0; r < g->rows; r++)
        dtm_grid_blank_line(dtm_grid_visible_line(g, r),
                           DTM_COLOR_DEFAULT, DTM_COLOR_DEFAULT, 0);
}

void dtm_grid_clear_scrollback(DtmGrid *g)
{
    g->history = 0;
}

void dtm_grid_reset(DtmGrid *g)
{
    g->start = 0;
    g->history = 0;
    for (int i = 0; i < g->cap; i++)
        dtm_grid_blank_line(&g->lines[i], DTM_COLOR_DEFAULT,
                           DTM_COLOR_DEFAULT, 0);
}

static bool grid_grow(DtmGrid *g, int new_cap)
{
    if (!g || new_cap <= g->cap)
        return true;
    int max_cap = g->rows + g->scrollback;
    if (new_cap > max_cap)
        new_cap = max_cap;
    if (new_cap <= g->cap || new_cap < g->rows + g->history)
        return false;

    DtmLine *lines = calloc((size_t)new_cap, sizeof *lines);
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
        DtmLine *src = &g->lines[ring_idx(g, i - g->history)];
        copy_line(&lines[i], src);
    }
    for (int r = 0; r < g->rows; r++) {
        DtmLine *src = &g->lines[ring_idx(g, r)];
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

static void grid_reserve_history(DtmGrid *g)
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

void dtm_grid_scroll_up(DtmGrid *g, int top, int bottom, int n)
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
            dtm_grid_blank_line(&g->lines[bottom_idx],
                               DTM_COLOR_DEFAULT, DTM_COLOR_DEFAULT, 0);
        }
        return;
    }

    int count = bottom - top + 1;
    if (n > count)
        n = count;
    for (int k = 0; k < n; k++) {
        for (int r = top; r < bottom; r++) {
            DtmLine *dst = &g->lines[(g->start + r) % g->cap];
            DtmLine *src = &g->lines[(g->start + r + 1) % g->cap];
            copy_line(dst, src);
        }
        DtmLine *last = &g->lines[(g->start + bottom) % g->cap];
        dtm_grid_blank_line(last, DTM_COLOR_DEFAULT, DTM_COLOR_DEFAULT, 0);
    }
}

void dtm_grid_scroll_down(DtmGrid *g, int top, int bottom, int n)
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
            DtmLine *dst = &g->lines[(g->start + r) % g->cap];
            DtmLine *src = &g->lines[(g->start + r - 1) % g->cap];
            copy_line(dst, src);
        }
        DtmLine *first = &g->lines[(g->start + top) % g->cap];
        dtm_grid_blank_line(first, DTM_COLOR_DEFAULT, DTM_COLOR_DEFAULT, 0);
    }
}
