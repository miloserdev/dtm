#ifndef CTERM_LAYOUT_H
#define CTERM_LAYOUT_H

#include "cterm/common.h"

typedef enum {
    CT_SPLIT_X = 0, /* children side by side */
    CT_SPLIT_Y = 1, /* children stacked */
} CtSplitAxis;

typedef struct CtPane {
    struct CtPane *parent;
    struct CtPane *a, *b;
    CtSplitAxis axis;
    float ratio;
    bool leaf;
    int id;
    void *data;      /* owned by the application */
    CtRect rect;     /* assigned by ct_layout_compute */
    CtRect content;  /* rect inset by border width */
    bool visible;
} CtPane;

typedef struct {
    CtPane *root;
    CtPane *active;
    int id;
    int next_pane_id;
    bool bell;
    bool activity;
    char title[256];
} CtTab;

typedef struct {
    CtTab **tabs;
    int ntabs;
    int cap;
    int active;
    int next_tab_id;
} CtLayout;

typedef void (*CtLeafVisitor)(CtPane *pane, void *user);

void ct_layout_init(CtLayout *l);
void ct_layout_free(CtLayout *l);

CtTab *ct_layout_active(CtLayout *l);
CtTab *ct_layout_tab_new(CtLayout *l);
bool ct_layout_tab_close(CtLayout *l, int index);
void ct_layout_tab_select(CtLayout *l, int index);
void ct_layout_tab_next(CtLayout *l, int delta);
int ct_layout_tab_index(CtLayout *l, CtTab *tab);

CtPane *ct_layout_split(CtTab *tab, CtPane *leaf, CtSplitAxis axis);
void *ct_layout_close_pane(CtLayout *l, CtTab *tab, CtPane *leaf,
                           CtPane **new_active);
CtPane *ct_layout_move(CtLayout *l, CtPane *src, CtPane *dst,
                       CtSplitAxis axis, bool new_on_a, void **moved_data);
/* The caller owns pane data: after a move it must relink its pane->user
 * pointers to the returned child and to dst's remaining child. */

CtPane *ct_layout_divider_at(CtTab *tab, float x, float y, int gap,
                             CtSplitAxis *axis);
CtPane *ct_layout_divider_at_ex(CtTab *tab, float x, float y, int gap_x,
                                int gap_y, CtSplitAxis *axis);
bool ct_layout_drag_divider(CtPane *split, float x, float y, int gap);
bool ct_layout_drag_divider_ex(CtPane *split, float x, float y, int gap_x,
                               int gap_y);
int ct_layout_drop_quadrant(const CtPane *target, float x, float y);
CtRect ct_layout_quadrant_rect(const CtPane *target, int quad);

void ct_layout_focus(CtTab *tab, CtPane *pane);
void ct_layout_focus_dir(CtTab *tab, CtPane *from, int dx, int dy);
void ct_layout_cycle_focus(CtTab *tab, int delta);
void ct_layout_resize_pane(CtTab *tab, CtPane *pane, int dx, int dy,
                           float amount);

void ct_layout_compute(CtTab *tab, CtRect area, int gap, int inset,
                       CtPane *zoom);
void ct_layout_compute_ex(CtTab *tab, CtRect area, int gap_x, int gap_y,
                          int inset, CtPane *zoom);
void ct_layout_each_leaf(CtTab *tab, CtLeafVisitor fn, void *user);
CtPane *ct_layout_first_leaf(CtPane *pane);

#endif
