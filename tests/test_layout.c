#include "cterm/layout.h"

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
    CtLayout l;
    ct_layout_init(&l);

    CtTab *tab = ct_layout_tab_new(&l);
    CHECK(tab != NULL);
    CHECK(l.ntabs == 1 && l.active == 0);
    CHECK(tab->root && tab->root->leaf);
    CHECK(!tab->bell && !tab->activity);

    CtPane *root = tab->root;
    CtPane *right = ct_layout_split(tab, root, CT_SPLIT_X);
    CHECK(right != NULL);
    CHECK(!root->leaf && root->axis == CT_SPLIT_X);
    CHECK(tab->active == right);
    CHECK(right->parent == root);

    CtPane *m2 = ct_layout_split(tab, right, CT_SPLIT_Y);
    CHECK(m2 != NULL);
    CHECK(!right->leaf && right->axis == CT_SPLIT_Y);
    CtPane *m1 = right->a;
    CtPane *left = root->a;
    CHECK(left->leaf && m1->leaf && m2->leaf);

    CtRect area = {0.0f, 0.0f, 1000.0f, 600.0f};
    ct_layout_compute(tab, area, 10, 2, NULL);
    CHECK(left->rect.x == 0.0f && left->rect.w == 495.0f);
    CHECK(m1->rect.x == 505.0f && m1->rect.w == 495.0f);
    CHECK(m1->rect.y == 0.0f && m1->rect.h == 295.0f);
    CHECK(m2->rect.y == 305.0f && m2->rect.h == 295.0f);
    CHECK(m2->content.x == 507.0f && m2->content.y == 307.0f);
    CHECK(m2->content.w == 491.0f && m2->content.h == 291.0f);
    CHECK(left->visible && m1->visible && m2->visible);

    ct_layout_focus(tab, left);
    ct_layout_focus_dir(tab, left, 1, 0);
    CHECK(tab->active == m1 || tab->active == m2);
    ct_layout_focus_dir(tab, m1, 0, 1);
    CHECK(tab->active == m2);
    ct_layout_focus_dir(tab, m2, 0, -1);
    CHECK(tab->active == m1);

    ct_layout_focus(tab, left);
    ct_layout_cycle_focus(tab, 1);
    CHECK(tab->active == m1);
    ct_layout_cycle_focus(tab, 1);
    CHECK(tab->active == m2);
    ct_layout_cycle_focus(tab, 1);
    CHECK(tab->active == left);
    ct_layout_cycle_focus(tab, -1);
    CHECK(tab->active == m2);

    /* Growing the bottom pane upwards must increase its height. */
    ct_layout_resize_pane(tab, m2, 0, -1, 0.1f);
    ct_layout_compute(tab, area, 10, 2, NULL);
    CHECK(m2->rect.h > 295.0f);
    CHECK(m1->rect.h < 295.0f);

    /* Shrinking the bottom pane downward must also work. */
    float h1 = m1->rect.h;
    float h2 = m2->rect.h;
    ct_layout_resize_pane(tab, m2, 0, 1, 0.1f);
    ct_layout_compute(tab, area, 10, 2, NULL);
    CHECK(m2->rect.h < h2 && m1->rect.h > h1);

    /* Shrinking the top pane upward must work as well. */
    h1 = m1->rect.h;
    h2 = m2->rect.h;
    ct_layout_resize_pane(tab, m1, 0, -1, 0.1f);
    ct_layout_compute(tab, area, 10, 2, NULL);
    CHECK(m1->rect.h < h1 && m2->rect.h > h2);

    /* Zoom shows only one leaf at full size. */
    ct_layout_compute(tab, area, 10, 2, m2);
    CHECK(!left->visible && !m1->visible && m2->visible);
    CHECK(m2->rect.w == 1000.0f && m2->rect.h == 600.0f);
    ct_layout_compute(tab, area, 10, 2, NULL);

    /* Closing the bottom pane leaves its sibling as the active pane. */
    m2->data = (void *)0x1234;
    CtPane *new_active = NULL;
    void *data = ct_layout_close_pane(&l, tab, m2, &new_active);
    CHECK(data == (void *)0x1234);
    CHECK(tab->active == m1);
    CHECK(new_active == m1);
    CHECK(root->b == m1);

    /* Closing the last right-side pane collapses the tree to the left leaf. */
    data = ct_layout_close_pane(&l, tab, m1, &new_active);
    CHECK(data == NULL);
    CHECK(tab->root == left);
    CHECK(left->parent == NULL);
    CHECK(tab->active == left);

    CtTab *tab2 = ct_layout_tab_new(&l);
    CHECK(tab2 != NULL && l.ntabs == 2 && l.active == 1);
    ct_layout_tab_next(&l, -1);
    CHECK(l.active == 0);
    ct_layout_tab_next(&l, 1);
    CHECK(l.active == 1);
    ct_layout_tab_select(&l, 0);
    CHECK(l.active == 0);

    CHECK(ct_layout_tab_close(&l, 0));
    CHECK(l.ntabs == 1 && l.active == 0);
    CHECK(ct_layout_tab_close(&l, 0));
    CHECK(l.ntabs == 0 && l.active == -1);

    ct_layout_free(&l);

    /* Divider hit testing, dragging and drop quadrants. */
    {
        CtLayout m;
        ct_layout_init(&m);
        CtTab *mt = ct_layout_tab_new(&m);
        CtPane *root = mt->root;
        CtPane *right = ct_layout_split(mt, root, CT_SPLIT_X);
        CtPane *left_leaf = root->a;
        ct_layout_compute(mt, area, 10, 2, NULL);

        CtSplitAxis ax = CT_SPLIT_Y;
        CtPane *div = ct_layout_divider_at(mt, 500.0f, 100.0f, 10, &ax);
        CHECK(div == root && ax == CT_SPLIT_X);

        CHECK(ct_layout_drag_divider(root, 700.0f, 100.0f, 10));
        CHECK(root->ratio > 0.6f);
        ct_layout_compute(mt, area, 10, 2, NULL);
        CHECK(left_leaf->rect.w > 495.0f);

        CtPane *sub = ct_layout_split(mt, right, CT_SPLIT_Y);
        ct_layout_compute(mt, area, 10, 2, NULL);
        float sub_div_x = right->rect.x + 30.0f;
        float sub_div_y = (sub->parent->a->rect.y + sub->parent->a->rect.h +
                           sub->rect.y) * 0.5f;
        ax = CT_SPLIT_X;
        div = ct_layout_divider_at(mt, sub_div_x, sub_div_y, 10, &ax);
        CHECK(div == sub->parent && ax == CT_SPLIT_Y);

        float ry = right->rect.y;
        float rh = right->rect.h;
        CHECK(ct_layout_drop_quadrant(right, right->rect.x + 2.0f,
                                      ry + rh * 0.5f) == 0);
        CHECK(ct_layout_drop_quadrant(right, right->rect.x + right->rect.w - 2.0f,
                                      ry + rh * 0.5f) == 2);
        CHECK(ct_layout_drop_quadrant(right, right->rect.x + right->rect.w * 0.5f,
                                      ry + 2.0f) == 1);
        CHECK(ct_layout_drop_quadrant(right, right->rect.x + right->rect.w * 0.5f,
                                      ry + rh - 2.0f) == 3);

        CtRect qr = ct_layout_quadrant_rect(right, 2);
        CHECK(qr.x == right->rect.x + right->rect.w * 0.5f);
        CHECK(qr.w == right->rect.w * 0.5f);
        qr = ct_layout_quadrant_rect(right, 1);
        CHECK(qr.h == right->rect.h * 0.5f);

        ct_layout_free(&m);
    }

    /* Moving a pane inside a tab: left pane dropped on the right half. */
    {
        CtLayout m;
        ct_layout_init(&m);
        CtTab *mt = ct_layout_tab_new(&m);
        CtPane *root = mt->root;
        CtPane *other = ct_layout_split(mt, root, CT_SPLIT_X);
        CtPane *moved_leaf = root->a;
        moved_leaf->data = (void *)(uintptr_t)0xAAA;
        other->data = (void *)(uintptr_t)0xBBB;
        ct_layout_compute(mt, area, 10, 2, NULL);

        void *moved = NULL;
        CtPane *fresh = ct_layout_move(&m, moved_leaf, other, CT_SPLIT_X,
                                       false, &moved);
        CHECK(fresh != NULL);
        CHECK(moved == (void *)(uintptr_t)0xAAA);
        CHECK(fresh->data == (void *)(uintptr_t)0xAAA);
        CHECK(mt->root == other && !other->leaf);
        CHECK(other->a->data == (void *)(uintptr_t)0xBBB);
        CHECK(other->b == fresh);
        CHECK(mt->active == fresh);
        ct_layout_compute(mt, area, 10, 2, NULL);
        CHECK(fresh->visible && fresh->rect.x > other->a->rect.x);
        CHECK(m.ntabs == 1);
        ct_layout_free(&m);
    }

    /* Moving the only pane of a tab closes that tab. */
    {
        CtLayout m;
        ct_layout_init(&m);
        CtTab *t1 = ct_layout_tab_new(&m);
        CtPane *a = t1->root;
        a->data = (void *)(uintptr_t)0xDDD;
        CtTab *t2 = ct_layout_tab_new(&m);
        CtPane *b = t2->root;
        b->data = (void *)(uintptr_t)0xEEE;
        ct_layout_compute(t1, area, 10, 2, NULL);
        ct_layout_compute(t2, area, 10, 2, NULL);

        void *moved = NULL;
        CtPane *fresh = ct_layout_move(&m, a, b, CT_SPLIT_X, true, &moved);
        CHECK(fresh != NULL);
        CHECK(moved == (void *)(uintptr_t)0xDDD);
        CHECK(m.ntabs == 1);
        CHECK(ct_layout_active(&m) == t2);
        CHECK(!b->leaf && b->a == fresh);
        CHECK(fresh->data == (void *)(uintptr_t)0xDDD);
        CHECK(b->b->data == (void *)(uintptr_t)0xEEE);
        ct_layout_compute(t2, area, 10, 2, NULL);
        CHECK(fresh->rect.x < b->b->rect.x);
        ct_layout_free(&m);
    }

    if (failures) {
        fprintf(stderr, "%d test(s) failed\n", failures);
        return 1;
    }
    printf("all layout tests passed\n");
    return 0;
}
