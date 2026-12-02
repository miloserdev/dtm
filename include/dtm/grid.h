#ifndef DTM_GRID_H
#define DTM_GRID_H

#include "dtm/common.h"

enum {
    DTM_ATTR_BOLD = 1u << 0,
    DTM_ATTR_ITALIC = 1u << 1,
    DTM_ATTR_UNDERLINE = 1u << 2,
    DTM_ATTR_REVERSE = 1u << 3,
    DTM_ATTR_DIM = 1u << 4,
    DTM_ATTR_BLINK = 1u << 5,
    DTM_ATTR_STRIKE = 1u << 6,
    DTM_ATTR_HIDDEN = 1u << 7,
    DTM_ATTR_WIDE = 1u << 8,
    DTM_ATTR_WIDE_CONT = 1u << 9,
};

/* Encoded color: 0 = default, index palette, or 24-bit RGB. */
#define DTM_COLOR_DEFAULT 0u
#define DTM_COLOR_INDEX(i) (0x40000000u | ((uint32_t)(i) & 0xFFu))
#define DTM_COLOR_RGB(r, g, b) \
    (0x80000000u | (((uint32_t)(r) & 0xFFu) << 16) | \
     (((uint32_t)(g) & 0xFFu) << 8) | ((uint32_t)(b) & 0xFFu))
#define DTM_COLOR_TYPE(c) ((c) >> 30)
#define DTM_COLOR_IS_INDEX(c) (DTM_COLOR_TYPE(c) == 1u)
#define DTM_COLOR_IS_RGB(c) (DTM_COLOR_TYPE(c) == 2u)
#define DTM_COLOR_INDEX_OF(c) ((c) & 0xFFu)
#define DTM_COLOR_R_OF(c) (((c) >> 16) & 0xFFu)
#define DTM_COLOR_G_OF(c) (((c) >> 8) & 0xFFu)
#define DTM_COLOR_B_OF(c) ((c) & 0xFFu)

typedef struct {
    uint32_t cp;      /* base codepoint, 0 for wide continuation */
    uint32_t comb;    /* one combining codepoint, 0 if none */
    uint32_t fg;
    uint32_t bg;
    uint16_t flags;
} DtmCell;

typedef struct {
    DtmCell *cells;
    int cols;
} DtmLine;

typedef struct {
    DtmLine *lines;   /* ring buffer of cap lines */
    int cap;
    int rows;        /* visible rows */
    int cols;
    int scrollback;  /* max history lines */
    int start;       /* ring index of visible row 0 */
    int history;     /* lines available above visible area */
} DtmGrid;

bool dtm_grid_init(DtmGrid *g, int rows, int cols, int scrollback);
void dtm_grid_free(DtmGrid *g);
bool dtm_grid_resize(DtmGrid *g, int rows, int cols);
/* Build a resized copy without modifying src. The copy keeps the bottom
 * visible rows and pushes removed top rows into scrollback. */
bool dtm_grid_resize_copy(const DtmGrid *src, int rows, int cols, DtmGrid *out);

DtmLine *dtm_grid_visible_line(DtmGrid *g, int row);
DtmLine *dtm_grid_view_line(DtmGrid *g, int view_offset, int row);
DtmLine *dtm_grid_abs_line(DtmGrid *g, int logical);
int dtm_grid_history(const DtmGrid *g);

void dtm_grid_blank_line(DtmLine *line, uint32_t fg, uint32_t bg, uint16_t flags);
void dtm_grid_clear(DtmGrid *g);
void dtm_grid_clear_scrollback(DtmGrid *g);
void dtm_grid_reset(DtmGrid *g);

/* Scroll the [top,bottom] row region. Full-screen up feeds scrollback. */
void dtm_grid_scroll_up(DtmGrid *g, int top, int bottom, int n);
void dtm_grid_scroll_down(DtmGrid *g, int top, int bottom, int n);

#endif
