#ifndef CTERM_GRID_H
#define CTERM_GRID_H

#include "cterm/common.h"

enum {
    CT_ATTR_BOLD = 1u << 0,
    CT_ATTR_ITALIC = 1u << 1,
    CT_ATTR_UNDERLINE = 1u << 2,
    CT_ATTR_REVERSE = 1u << 3,
    CT_ATTR_DIM = 1u << 4,
    CT_ATTR_BLINK = 1u << 5,
    CT_ATTR_STRIKE = 1u << 6,
    CT_ATTR_HIDDEN = 1u << 7,
    CT_ATTR_WIDE = 1u << 8,
    CT_ATTR_WIDE_CONT = 1u << 9,
};

/* Encoded color: 0 = default, index palette, or 24-bit RGB. */
#define CT_COLOR_DEFAULT 0u
#define CT_COLOR_INDEX(i) (0x40000000u | ((uint32_t)(i) & 0xFFu))
#define CT_COLOR_RGB(r, g, b) \
    (0x80000000u | (((uint32_t)(r) & 0xFFu) << 16) | \
     (((uint32_t)(g) & 0xFFu) << 8) | ((uint32_t)(b) & 0xFFu))
#define CT_COLOR_TYPE(c) ((c) >> 30)
#define CT_COLOR_IS_INDEX(c) (CT_COLOR_TYPE(c) == 1u)
#define CT_COLOR_IS_RGB(c) (CT_COLOR_TYPE(c) == 2u)
#define CT_COLOR_INDEX_OF(c) ((c) & 0xFFu)
#define CT_COLOR_R_OF(c) (((c) >> 16) & 0xFFu)
#define CT_COLOR_G_OF(c) (((c) >> 8) & 0xFFu)
#define CT_COLOR_B_OF(c) ((c) & 0xFFu)

typedef struct {
    uint32_t cp;      /* base codepoint, 0 for wide continuation */
    uint32_t comb;    /* one combining codepoint, 0 if none */
    uint32_t fg;
    uint32_t bg;
    uint16_t flags;
} CtCell;

typedef struct {
    CtCell *cells;
    int cols;
} CtLine;

typedef struct {
    CtLine *lines;   /* ring buffer of cap lines */
    int cap;
    int rows;        /* visible rows */
    int cols;
    int scrollback;  /* max history lines */
    int start;       /* ring index of visible row 0 */
    int history;     /* lines available above visible area */
} CtGrid;

bool ct_grid_init(CtGrid *g, int rows, int cols, int scrollback);
void ct_grid_free(CtGrid *g);
bool ct_grid_resize(CtGrid *g, int rows, int cols);
/* Build a resized copy without modifying src. The copy keeps the bottom
 * visible rows and pushes removed top rows into scrollback. */
bool ct_grid_resize_copy(const CtGrid *src, int rows, int cols, CtGrid *out);

CtLine *ct_grid_visible_line(CtGrid *g, int row);
CtLine *ct_grid_view_line(CtGrid *g, int view_offset, int row);
CtLine *ct_grid_abs_line(CtGrid *g, int logical);
int ct_grid_history(const CtGrid *g);

void ct_grid_blank_line(CtLine *line, uint32_t fg, uint32_t bg, uint16_t flags);
void ct_grid_clear(CtGrid *g);
void ct_grid_clear_scrollback(CtGrid *g);
void ct_grid_reset(CtGrid *g);

/* Scroll the [top,bottom] row region. Full-screen up feeds scrollback. */
void ct_grid_scroll_up(CtGrid *g, int top, int bottom, int n);
void ct_grid_scroll_down(CtGrid *g, int top, int bottom, int n);

#endif
