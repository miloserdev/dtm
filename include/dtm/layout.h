#ifndef DTM_LAYOUT_H
#define DTM_LAYOUT_H

#include "dtm/common.h"

typedef enum {
    DTM_SPLIT_X = 0, /* children side by side */
    DTM_SPLIT_Y = 1, /* children stacked */
} DtmSplitAxis;

typedef struct DtmPane {
    struct DtmPane *parent;
    struct DtmPane *a, *b;
    DtmSplitAxis axis;
    float ratio;
    bool leaf;
    int id;
    void *data;      /* owned by the application */
    DtmRect rect;     /* assigned by dtm_layout_compute */
    DtmRect content;  /* rect inset by border width */
    bool visible;
} DtmPane;

typedef struct {
    DtmPane *root;
    DtmPane *active;
    int id;
    int next_pane_id;
    bool bell;
    bool activity;
    char title[256];
} DtmTab;

typedef struct {
    DtmTab **tabs;
    int ntabs;
    int cap;
    int active;
    int next_tab_id;
} DtmLayout;

typedef void (*DtmLeafVisitor)(DtmPane *pane, void *user);

void dtm_layout_init(DtmLayout *l);
void dtm_layout_free(DtmLayout *l);

DtmTab *dtm_layout_active(DtmLayout *l);
DtmTab *dtm_layout_tab_new(DtmLayout *l);
bool dtm_layout_tab_close(DtmLayout *l, int index);
void dtm_layout_tab_select(DtmLayout *l, int index);
void dtm_layout_tab_next(DtmLayout *l, int delta);
int dtm_layout_tab_index(DtmLayout *l, DtmTab *tab);

DtmPane *dtm_layout_split(DtmTab *tab, DtmPane *leaf, DtmSplitAxis axis);
void *dtm_layout_close_pane(DtmLayout *l, DtmTab *tab, DtmPane *leaf,
                           DtmPane **new_active);
DtmPane *dtm_layout_move(DtmLayout *l, DtmPane *src, DtmPane *dst,
                       DtmSplitAxis axis, bool new_on_a, void **moved_data);
/* The caller owns pane data: after a move it must relink its pane->user
 * pointers to the returned child and to dst's remaining child. */

DtmPane *dtm_layout_divider_at(DtmTab *tab, float x, float y, int gap,
                             DtmSplitAxis *axis);
DtmPane *dtm_layout_divider_at_ex(DtmTab *tab, float x, float y, int gap_x,
                                int gap_y, DtmSplitAxis *axis);
bool dtm_layout_drag_divider(DtmPane *split, float x, float y, int gap);
bool dtm_layout_drag_divider_ex(DtmPane *split, float x, float y, int gap_x,
                               int gap_y);
int dtm_layout_drop_quadrant(const DtmPane *target, float x, float y);
DtmRect dtm_layout_quadrant_rect(const DtmPane *target, int quad);

void dtm_layout_focus(DtmTab *tab, DtmPane *pane);
void dtm_layout_focus_dir(DtmTab *tab, DtmPane *from, int dx, int dy);
void dtm_layout_cycle_focus(DtmTab *tab, int delta);
void dtm_layout_resize_pane(DtmTab *tab, DtmPane *pane, int dx, int dy,
                           float amount);

void dtm_layout_compute(DtmTab *tab, DtmRect area, int gap, int inset,
                       DtmPane *zoom);
void dtm_layout_compute_ex(DtmTab *tab, DtmRect area, int gap_x, int gap_y,
                          int inset, DtmPane *zoom);
void dtm_layout_each_leaf(DtmTab *tab, DtmLeafVisitor fn, void *user);
DtmPane *dtm_layout_first_leaf(DtmPane *pane);

#endif
