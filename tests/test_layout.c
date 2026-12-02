#include "dtm/layout.h"

static int failures;

#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                    \
        }                                                                  \
    } while (0)

int main(void)
{
    DtmLayout l;
    dtm_layout_init(&l);

    DtmTab *tab = dtm_layout_tab_new(&l);
    CHECK(tab != NULL);
    CHECK(l.ntabs == 1 && l.active == 0);
    CHECK(tab->root && tab->root->leaf);
    CHECK(!tab->bell && !tab->activity);

    DtmPane *root = tab->root;
    DtmPane *right = dtm_layout_split(tab, root, DTM_SPLIT_X);
    CHECK(right != NULL);
    CHECK(!root->leaf && root->axis == DTM_SPLIT_X);
    CHECK(tab->active == right);
    CHECK(right->parent == root);

    DtmPane *m2 = dtm_layout_split(tab, right, DTM_SPLIT_Y);
    CHECK(m2 != NULL);
    CHECK(!right->leaf && right->axis == DTM_SPLIT_Y);
    DtmPane *m1 = right->a;
    DtmPane *left = root->a;
    CHECK(left->leaf && m1->leaf && m2->leaf);

    DtmRect area = {0.0f, 0.0f, 1000.0f, 600.0f};
    dtm_layout_compute(tab, area, 10, 2, NULL);
    CHECK(left->rect.x == 0.0f && left->rect.w == 495.0f);
    CHECK(m1->rect.x == 505.0f && m1->rect.w == 495.0f);
    CHECK(m1->rect.y == 0.0f && m1->rect.h == 295.0f);
    CHECK(m2->rect.y == 305.0f && m2->rect.h == 295.0f);
    CHECK(m2->content.x == 507.0f && m2->content.y == 307.0f);
    CHECK(m2->content.w == 491.0f && m2->content.h == 291.0f);
    CHECK(left->visible && m1->visible && m2->visible);

    dtm_layout_focus(tab, left);
    dtm_layout_focus_dir(tab, left, 1, 0);
    CHECK(tab->active == m1 || tab->active == m2);
    dtm_layout_focus_dir(tab, m1, 0, 1);
    CHECK(tab->active == m2);
    dtm_layout_focus_dir(tab, m2, 0, -1);
    CHECK(tab->active == m1);

    dtm_layout_focus(tab, left);
    dtm_layout_cycle_focus(tab, 1);
    CHECK(tab->active == m1);
    dtm_layout_cycle_focus(tab, 1);
    CHECK(tab->active == m2);
    dtm_layout_cycle_focus(tab, 1);
    CHECK(tab->active == left);
    dtm_layout_cycle_focus(tab, -1);
    CHECK(tab->active == m2);

    /* Growing the bottom pane upwards must increase its height. */
    dtm_layout_resize_pane(tab, m2, 0, -1, 0.1f);
    dtm_layout_compute(tab, area, 10, 2, NULL);
    CHECK(m2->rect.h > 295.0f);
    CHECK(m1->rect.h < 295.0f);

    /* Shrinking the bottom pane downward must also work. */
    float h1 = m1->rect.h;
    float h2 = m2->rect.h;
    dtm_layout_resize_pane(tab, m2, 0, 1, 0.1f);
    dtm_layout_compute(tab, area, 10, 2, NULL);
    CHECK(m2->rect.h < h2 && m1->rect.h > h1);

    /* Shrinking the top pane upward must work as well. */
    h1 = m1->rect.h;
    h2 = m2->rect.h;
    dtm_layout_resize_pane(tab, m1, 0, -1, 0.1f);
    dtm_layout_compute(tab, area, 10, 2, NULL);
    CHECK(m1->rect.h < h1 && m2->rect.h > h2);

    /* Zoom shows only one leaf at full size. */
    dtm_layout_compute(tab, area, 10, 2, m2);
    CHECK(!left->visible && !m1->visible && m2->visible);
    CHECK(m2->rect.w == 1000.0f && m2->rect.h == 600.0f);
    dtm_layout_compute(tab, area, 10, 2, NULL);

    /* Closing the bottom pane leaves its sibling as the active pane. */
    m2->data = (void *)0x1234;
    DtmPane *new_active = NULL;
    void *data = dtm_layout_close_pane(&l, tab, m2, &new_active);
    CHECK(data == (void *)0x1234);
    CHECK(tab->active == m1);
    CHECK(new_active == m1);
    CHECK(root->b == m1);

    /* Closing the last right-side pane collapses the tree to the left leaf. */
    data = dtm_layout_close_pane(&l, tab, m1, &new_active);
    CHECK(data == NULL);
    CHECK(tab->root == left);
    CHECK(left->parent == NULL);
    CHECK(tab->active == left);

    DtmTab *tab2 = dtm_layout_tab_new(&l);
    CHECK(tab2 != NULL && l.ntabs == 2 && l.active == 1);
    dtm_layout_tab_next(&l, -1);
    CHECK(l.active == 0);
    dtm_layout_tab_next(&l, 1);
    CHECK(l.active == 1);
    dtm_layout_tab_select(&l, 0);
    CHECK(l.active == 0);

    CHECK(dtm_layout_tab_close(&l, 0));
    CHECK(l.ntabs == 1 && l.active == 0);
    CHECK(dtm_layout_tab_close(&l, 0));
    CHECK(l.ntabs == 0 && l.active == -1);

    dtm_layout_free(&l);

    /* Divider hit testing, dragging and drop quadrants. */
    {
        DtmLayout m;
        dtm_layout_init(&m);
        DtmTab *mt = dtm_layout_tab_new(&m);
        DtmPane *root = mt->root;
        DtmPane *right = dtm_layout_split(mt, root, DTM_SPLIT_X);
        DtmPane *left_leaf = root->a;
        dtm_layout_compute(mt, area, 10, 2, NULL);

        DtmSplitAxis ax = DTM_SPLIT_Y;
        DtmPane *div = dtm_layout_divider_at(mt, 500.0f, 100.0f, 10, &ax);
        CHECK(div == root && ax == DTM_SPLIT_X);

        CHECK(dtm_layout_drag_divider(root, 700.0f, 100.0f, 10));
        CHECK(root->ratio > 0.6f);
        dtm_layout_compute(mt, area, 10, 2, NULL);
        CHECK(left_leaf->rect.w > 495.0f);

        DtmPane *sub = dtm_layout_split(mt, right, DTM_SPLIT_Y);
        dtm_layout_compute(mt, area, 10, 2, NULL);
        float sub_div_x = right->rect.x + 30.0f;
        float sub_div_y = (sub->parent->a->rect.y + sub->parent->a->rect.h +
                           sub->rect.y) * 0.5f;
        ax = DTM_SPLIT_X;
        div = dtm_layout_divider_at(mt, sub_div_x, sub_div_y, 10, &ax);
        CHECK(div == sub->parent && ax == DTM_SPLIT_Y);

        float ry = right->rect.y;
        float rh = right->rect.h;
        CHECK(dtm_layout_drop_quadrant(right, right->rect.x + 2.0f,
                                      ry + rh * 0.5f) == 0);
        CHECK(dtm_layout_drop_quadrant(right, right->rect.x + right->rect.w - 2.0f,
                                      ry + rh * 0.5f) == 2);
        CHECK(dtm_layout_drop_quadrant(right, right->rect.x + right->rect.w * 0.5f,
                                      ry + 2.0f) == 1);
        CHECK(dtm_layout_drop_quadrant(right, right->rect.x + right->rect.w * 0.5f,
                                      ry + rh - 2.0f) == 3);

        DtmRect qr = dtm_layout_quadrant_rect(right, 2);
        CHECK(qr.x == right->rect.x + right->rect.w * 0.5f);
        CHECK(qr.w == right->rect.w * 0.5f);
        qr = dtm_layout_quadrant_rect(right, 1);
        CHECK(qr.h == right->rect.h * 0.5f);

        dtm_layout_free(&m);
    }

    /* Moving a pane inside a tab: left pane dropped on the right half. */
    {
        DtmLayout m;
        dtm_layout_init(&m);
        DtmTab *mt = dtm_layout_tab_new(&m);
        DtmPane *root = mt->root;
        DtmPane *other = dtm_layout_split(mt, root, DTM_SPLIT_X);
        DtmPane *moved_leaf = root->a;
        moved_leaf->data = (void *)(uintptr_t)0xAAA;
        other->data = (void *)(uintptr_t)0xBBB;
        dtm_layout_compute(mt, area, 10, 2, NULL);

        void *moved = NULL;
        DtmPane *fresh = dtm_layout_move(&m, moved_leaf, other, DTM_SPLIT_X,
                                       false, &moved);
        CHECK(fresh != NULL);
        CHECK(moved == (void *)(uintptr_t)0xAAA);
        CHECK(fresh->data == (void *)(uintptr_t)0xAAA);
        CHECK(mt->root == other && !other->leaf);
        CHECK(other->a->data == (void *)(uintptr_t)0xBBB);
        CHECK(other->b == fresh);
        CHECK(mt->active == fresh);
        dtm_layout_compute(mt, area, 10, 2, NULL);
        CHECK(fresh->visible && fresh->rect.x > other->a->rect.x);
        CHECK(m.ntabs == 1);
        dtm_layout_free(&m);
    }

    /* Moving the only pane of a tab closes that tab. */
    {
        DtmLayout m;
        dtm_layout_init(&m);
        DtmTab *t1 = dtm_layout_tab_new(&m);
        DtmPane *a = t1->root;
        a->data = (void *)(uintptr_t)0xDDD;
        DtmTab *t2 = dtm_layout_tab_new(&m);
        DtmPane *b = t2->root;
        b->data = (void *)(uintptr_t)0xEEE;
        dtm_layout_compute(t1, area, 10, 2, NULL);
        dtm_layout_compute(t2, area, 10, 2, NULL);

        void *moved = NULL;
        DtmPane *fresh = dtm_layout_move(&m, a, b, DTM_SPLIT_X, true, &moved);
        CHECK(fresh != NULL);
        CHECK(moved == (void *)(uintptr_t)0xDDD);
        CHECK(m.ntabs == 1);
        CHECK(dtm_layout_active(&m) == t2);
        CHECK(!b->leaf && b->a == fresh);
        CHECK(fresh->data == (void *)(uintptr_t)0xDDD);
        CHECK(b->b->data == (void *)(uintptr_t)0xEEE);
        dtm_layout_compute(t2, area, 10, 2, NULL);
        CHECK(fresh->rect.x < b->b->rect.x);
        dtm_layout_free(&m);
    }

    if (failures) {
        fprintf(stderr, "%d test(s) failed\n", failures);
        return 1;
    }
    printf("all layout tests passed\n");
    return 0;
}
