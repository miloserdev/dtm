#include "dtm/layout.h"

static DtmPane *pane_new(DtmTab *tab)
{
    DtmPane *p = calloc(1, sizeof *p);
    if (!p)
        return NULL;
    p->leaf = true;
    p->ratio = 0.5f;
    p->id = ++tab->next_pane_id;
    p->visible = true;
    return p;
}

static void pane_free_tree(DtmPane *p)
{
    if (!p)
        return;
    pane_free_tree(p->a);
    pane_free_tree(p->b);
    free(p);
}

static bool tab_contains(DtmPane *root, DtmPane *p)
{
    if (!root)
        return false;
    if (root == p)
        return true;
    return tab_contains(root->a, p) || tab_contains(root->b, p);
}

void dtm_layout_init(DtmLayout *l)
{
    memset(l, 0, sizeof *l);
    l->active = -1;
}

void dtm_layout_free(DtmLayout *l)
{
    for (int i = 0; i < l->ntabs; i++) {
        pane_free_tree(l->tabs[i]->root);
        free(l->tabs[i]);
    }
    free(l->tabs);
    memset(l, 0, sizeof *l);
    l->active = -1;
}

DtmTab *dtm_layout_active(DtmLayout *l)
{
    if (l->active < 0 || l->active >= l->ntabs)
        return NULL;
    return l->tabs[l->active];
}

DtmTab *dtm_layout_tab_new(DtmLayout *l)
{
    if (l->ntabs == l->cap) {
        int cap = l->cap ? l->cap * 2 : 4;
        DtmTab **tabs = realloc(l->tabs, (size_t)cap * sizeof *tabs);
        if (!tabs)
            return NULL;
        l->tabs = tabs;
        l->cap = cap;
    }
    DtmTab *tab = calloc(1, sizeof *tab);
    if (!tab)
        return NULL;
    tab->id = ++l->next_tab_id;
    snprintf(tab->title, sizeof tab->title, "shell");
    tab->root = pane_new(tab);
    if (!tab->root) {
        free(tab);
        return NULL;
    }
    tab->active = tab->root;
    l->tabs[l->ntabs] = tab;
    l->active = l->ntabs;
    l->ntabs++;
    return tab;
}

bool dtm_layout_tab_close(DtmLayout *l, int index)
{
    if (index < 0 || index >= l->ntabs)
        return false;
    DtmTab *tab = l->tabs[index];
    pane_free_tree(tab->root);
    free(tab);
    for (int i = index; i + 1 < l->ntabs; i++)
        l->tabs[i] = l->tabs[i + 1];
    l->ntabs--;
    if (l->ntabs == 0) {
        l->active = -1;
    } else if (l->active > index || l->active >= l->ntabs) {
        l->active--;
        if (l->active < 0)
            l->active = 0;
    }
    return true;
}

void dtm_layout_tab_select(DtmLayout *l, int index)
{
    if (index >= 0 && index < l->ntabs)
        l->active = index;
}

void dtm_layout_tab_next(DtmLayout *l, int delta)
{
    if (l->ntabs <= 0)
        return;
    int idx = (l->active + delta) % l->ntabs;
    if (idx < 0)
        idx += l->ntabs;
    l->active = idx;
}

int dtm_layout_tab_index(DtmLayout *l, DtmTab *tab)
{
    if (!tab)
        return -1;
    for (int i = 0; i < l->ntabs; i++)
        if (l->tabs[i] == tab)
            return i;
    return -1;
}

DtmPane *dtm_layout_split(DtmTab *tab, DtmPane *leaf, DtmSplitAxis axis)
{
    if (!tab || !leaf || !leaf->leaf)
        return NULL;

    DtmPane *a = pane_new(tab);
    DtmPane *b = pane_new(tab);
    if (!a || !b) {
        free(a);
        free(b);
        return NULL;
    }

    /* Inherit the old pane identity/data in the first child. */
    a->data = leaf->data;
    leaf->data = NULL;
    a->id = leaf->id;

    leaf->leaf = false;
    leaf->axis = axis;
    leaf->ratio = 0.5f;
    leaf->a = a;
    leaf->b = b;
    a->parent = leaf;
    b->parent = leaf;

    tab->active = b;
    return b;
}

void *dtm_layout_close_pane(DtmLayout *l, DtmTab *tab, DtmPane *leaf,
                           DtmPane **new_active)
{
    (void)l;
    if (new_active)
        *new_active = NULL;
    if (!tab || !leaf || !leaf->leaf)
        return NULL;

    void *data = leaf->data;
    DtmPane *parent = leaf->parent;

    if (!parent) {
        tab->root = NULL;
        tab->active = NULL;
        free(leaf);
        return data;
    }

    DtmPane *sibling = parent->a == leaf ? parent->b : parent->a;
    DtmPane *grand = parent->parent;
    sibling->parent = grand;
    if (!grand) {
        tab->root = sibling;
    } else if (grand->a == parent) {
        grand->a = sibling;
    } else {
        grand->b = sibling;
    }
    free(leaf);
    free(parent);

    tab->active = dtm_layout_first_leaf(sibling);
    if (new_active)
        *new_active = tab->active;
    return data;
}

static DtmTab *tab_of(DtmLayout *l, DtmPane *node)
{
    if (!node)
        return NULL;
    for (int i = 0; i < l->ntabs; i++)
        if (tab_contains(l->tabs[i]->root, node))
            return l->tabs[i];
    return NULL;
}

DtmPane *dtm_layout_move(DtmLayout *l, DtmPane *src, DtmPane *dst,
                       DtmSplitAxis axis, bool new_on_a, void **moved_data)
{
    if (moved_data)
        *moved_data = NULL;
    if (!l || !src || !dst || !src->leaf || !dst->leaf || src == dst)
        return NULL;

    DtmTab *src_tab = tab_of(l, src);
    DtmTab *dst_tab = tab_of(l, dst);
    if (!src_tab || !dst_tab)
        return NULL;

    /* Allocate replacement children first so removal is not destructive
     * if we are out of memory. */
    DtmPane *ca = pane_new(dst_tab);
    DtmPane *cb = pane_new(dst_tab);
    if (!ca || !cb) {
        free(ca);
        free(cb);
        return NULL;
    }
    ca->parent = cb->parent = NULL;

    void *data = src->data;
    src->data = NULL;
    DtmPane *unused_active = NULL;
    dtm_layout_close_pane(l, src_tab, src, &unused_active);
    bool src_tab_empty = src_tab->root == NULL;

    DtmPane *inherit = new_on_a ? cb : ca;
    DtmPane *fresh = new_on_a ? ca : cb;
    inherit->data = dst->data;
    inherit->id = dst->id;
    fresh->data = data;
    dst->data = NULL;
    dst->leaf = false;
    dst->axis = axis;
    dst->ratio = 0.5f;
    dst->a = ca;
    dst->b = cb;
    ca->parent = dst;
    cb->parent = dst;
    dst_tab->active = fresh;

    if (src_tab_empty)
        dtm_layout_tab_close(l, dtm_layout_tab_index(l, src_tab));

    int dst_idx = dtm_layout_tab_index(l, dst_tab);
    if (dst_idx >= 0)
        l->active = dst_idx;

    if (moved_data)
        *moved_data = data;
    return fresh;
}

void dtm_layout_focus(DtmTab *tab, DtmPane *pane)
{
    if (tab && pane && pane->leaf)
        tab->active = pane;
}

static void divider_scan(DtmPane *p, float x, float y, int gap_x, int gap_y,
                         DtmPane **best, float *bestd, DtmSplitAxis *axis)
{
    if (!p || p->leaf)
        return;
    if (p->a && p->b) {
        int gap = p->axis == DTM_SPLIT_X ? gap_x : gap_y;
        float tol = fmaxf(4.0f, (float)gap * 0.5f + 4.0f);
        if (p->axis == DTM_SPLIT_X) {
            float cx = (p->a->rect.x + p->a->rect.w + p->b->rect.x) * 0.5f;
            if (fabsf(x - cx) <= tol && y >= p->rect.y &&
                y <= p->rect.y + p->rect.h) {
                float d = fabsf(x - cx);
                if (d < *bestd) {
                    *bestd = d;
                    *best = p;
                    *axis = DTM_SPLIT_X;
                }
            }
        } else {
            float cy = (p->a->rect.y + p->a->rect.h + p->b->rect.y) * 0.5f;
            if (fabsf(y - cy) <= tol && x >= p->rect.x &&
                x <= p->rect.x + p->rect.w) {
                float d = fabsf(y - cy);
                if (d < *bestd) {
                    *bestd = d;
                    *best = p;
                    *axis = DTM_SPLIT_Y;
                }
            }
        }
    }
    divider_scan(p->a, x, y, gap_x, gap_y, best, bestd, axis);
    divider_scan(p->b, x, y, gap_x, gap_y, best, bestd, axis);
}

DtmPane *dtm_layout_divider_at_ex(DtmTab *tab, float x, float y, int gap_x,
                                int gap_y, DtmSplitAxis *axis)
{
    if (!tab || !tab->root)
        return NULL;
    DtmPane *best = NULL;
    float bestd = 1e9f;
    DtmSplitAxis ax = DTM_SPLIT_X;
    divider_scan(tab->root, x, y, gap_x, gap_y, &best, &bestd, &ax);
    if (axis)
        *axis = ax;
    return best;
}

DtmPane *dtm_layout_divider_at(DtmTab *tab, float x, float y, int gap,
                             DtmSplitAxis *axis)
{
    return dtm_layout_divider_at_ex(tab, x, y, gap, gap, axis);
}

bool dtm_layout_drag_divider_ex(DtmPane *split, float x, float y, int gap_x,
                               int gap_y)
{
    if (!split || split->leaf)
        return false;
    float r = split->ratio;
    if (split->axis == DTM_SPLIT_X) {
        float avail = split->rect.w - (float)gap_x;
        if (avail > 1.0f)
            r = (x - split->rect.x) / avail;
    } else {
        float avail = split->rect.h - (float)gap_y;
        if (avail > 1.0f)
            r = (y - split->rect.y) / avail;
    }
    r = dtm_clampf(r, 0.05f, 0.95f);
    if (fabsf(r - split->ratio) <= 0.002f)
        return false;
    split->ratio = r;
    return true;
}

bool dtm_layout_drag_divider(DtmPane *split, float x, float y, int gap)
{
    return dtm_layout_drag_divider_ex(split, x, y, gap, gap);
}

int dtm_layout_drop_quadrant(const DtmPane *target, float x, float y)
{
    if (!target || target->rect.w <= 0.0f || target->rect.h <= 0.0f)
        return 0;
    float nx = (x - target->rect.x) / target->rect.w - 0.5f;
    float ny = (y - target->rect.y) / target->rect.h - 0.5f;
    if (fabsf(nx) > fabsf(ny))
        return nx < 0.0f ? 0 : 2;
    return ny < 0.0f ? 1 : 3;
}

DtmRect dtm_layout_quadrant_rect(const DtmPane *target, int quad)
{
    DtmRect r = target->rect;
    if (quad == 0) {
        r.w *= 0.5f;
    } else if (quad == 2) {
        r.x += r.w * 0.5f;
        r.w *= 0.5f;
    } else if (quad == 1) {
        r.h *= 0.5f;
    } else {
        r.y += r.h * 0.5f;
        r.h *= 0.5f;
    }
    return r;
}

static void collect_leaves(DtmPane *p, DtmPane **out, int *n, int max)
{
    if (!p || *n >= max)
        return;
    if (p->leaf) {
        out[(*n)++] = p;
        return;
    }
    collect_leaves(p->a, out, n, max);
    collect_leaves(p->b, out, n, max);
}

void dtm_layout_focus_dir(DtmTab *tab, DtmPane *from, int dx, int dy)
{
    if (!tab || !from)
        return;
    DtmPane *leaves[256];
    int n = 0;
    collect_leaves(tab->root, leaves, &n, (int)DTM_ARRAY_LEN(leaves));

    float fx = from->rect.x + from->rect.w * 0.5f;
    float fy = from->rect.y + from->rect.h * 0.5f;
    DtmPane *best = NULL;
    float best_score = 1e30f;

    for (int i = 0; i < n; i++) {
        DtmPane *p = leaves[i];
        if (p == from || !p->visible)
            continue;
        float cx = p->rect.x + p->rect.w * 0.5f;
        float cy = p->rect.y + p->rect.h * 0.5f;
        float primary, secondary;
        if (dx < 0) {
            if (cx >= fx) continue;
            primary = fx - cx;
            secondary = fabsf(cy - fy);
        } else if (dx > 0) {
            if (cx <= fx) continue;
            primary = cx - fx;
            secondary = fabsf(cy - fy);
        } else if (dy < 0) {
            if (cy >= fy) continue;
            primary = fy - cy;
            secondary = fabsf(cx - fx);
        } else if (dy > 0) {
            if (cy <= fy) continue;
            primary = cy - fy;
            secondary = fabsf(cx - fx);
        } else {
            continue;
        }
        float score = primary + secondary * 0.6f;
        if (score < best_score) {
            best_score = score;
            best = p;
        }
    }
    if (best)
        tab->active = best;
}

void dtm_layout_cycle_focus(DtmTab *tab, int delta)
{
    if (!tab || !tab->root || delta == 0)
        return;
    DtmPane *leaves[256];
    int n = 0;
    collect_leaves(tab->root, leaves, &n, (int)DTM_ARRAY_LEN(leaves));
    if (n == 0)
        return;
    int idx = -1;
    for (int i = 0; i < n; i++) {
        if (leaves[i] == tab->active) {
            idx = i;
            break;
        }
    }
    if (idx < 0)
        idx = delta > 0 ? -1 : 0;
    idx = (idx + delta) % n;
    if (idx < 0)
        idx += n;
    tab->active = leaves[idx];
}

void dtm_layout_resize_pane(DtmTab *tab, DtmPane *pane, int dx, int dy,
                           float amount)
{
    if (!tab || !pane)
        return;
    DtmSplitAxis want = dx != 0 ? DTM_SPLIT_X : DTM_SPLIT_Y;
    for (DtmPane *p = pane->parent; p; p = p->parent) {
        if (p->leaf || p->axis != want)
            continue;
        int d = want == DTM_SPLIT_X ? dx : dy;
        float delta = d > 0 ? amount : d < 0 ? -amount : 0.0f;
        if (delta == 0.0f)
            return;
        p->ratio = dtm_clampf(p->ratio + delta, 0.08f, 0.92f);
        return;
    }
}

static void mark_invisible(DtmPane *p)
{
    if (!p)
        return;
    p->visible = false;
    mark_invisible(p->a);
    mark_invisible(p->b);
}

static void compute_node(DtmPane *p, DtmRect r, int gap_x, int gap_y,
                         int inset, DtmPane *zoom)
{
    if (!p)
        return;
    p->rect = r;
    if (p->leaf) {
        p->content = dtm_rect_inset(r, (float)inset);
        p->visible = (zoom == NULL || zoom == p);
        return;
    }

    float gap = p->axis == DTM_SPLIT_X ? (float)gap_x : (float)gap_y;
    float avail_x = r.w - (p->axis == DTM_SPLIT_X ? gap : 0.0f);
    float avail_y = r.h - (p->axis == DTM_SPLIT_Y ? gap : 0.0f);
    if (avail_x < 0.0f) avail_x = 0.0f;
    if (avail_y < 0.0f) avail_y = 0.0f;

    DtmRect ra = r, rb = r;
    if (p->axis == DTM_SPLIT_X) {
        float wa = floorf(avail_x * p->ratio);
        ra.w = wa;
        rb.x = r.x + wa + (float)gap;
        rb.w = avail_x - wa;
    } else {
        float ha = floorf(avail_y * p->ratio);
        ra.h = ha;
        rb.y = r.y + ha + (float)gap;
        rb.h = avail_y - ha;
    }
    compute_node(p->a, ra, gap_x, gap_y, inset, zoom);
    compute_node(p->b, rb, gap_x, gap_y, inset, zoom);
}

void dtm_layout_compute_ex(DtmTab *tab, DtmRect area, int gap_x, int gap_y,
                          int inset, DtmPane *zoom)
{
    if (!tab || !tab->root)
        return;
    mark_invisible(tab->root);
    compute_node(tab->root, area, gap_x, gap_y, inset, zoom);
    if (zoom && zoom->leaf) {
        zoom->rect = area;
        zoom->content = dtm_rect_inset(area, (float)inset);
        zoom->visible = true;
    }
}

void dtm_layout_compute(DtmTab *tab, DtmRect area, int gap, int inset,
                       DtmPane *zoom)
{
    dtm_layout_compute_ex(tab, area, gap, gap, inset, zoom);
}

void dtm_layout_each_leaf(DtmTab *tab, DtmLeafVisitor fn, void *user)
{
    if (!tab || !fn)
        return;
    DtmPane *stack[256];
    int n = 0;
    if (tab->root)
        stack[n++] = tab->root;
    while (n > 0) {
        DtmPane *p = stack[--n];
        if (p->leaf) {
            fn(p, user);
        } else {
            if (p->b && n < (int)DTM_ARRAY_LEN(stack))
                stack[n++] = p->b;
            if (p->a && n < (int)DTM_ARRAY_LEN(stack))
                stack[n++] = p->a;
        }
    }
}

DtmPane *dtm_layout_first_leaf(DtmPane *pane)
{
    while (pane && !pane->leaf)
        pane = pane->a;
    return pane;
}
