#include "app_internal.h"

void app_selftest_mouse(App *a) {
  if (!getenv("DTM_SELFTEST_MOUSE"))
    return;
  DtmTab *tab = dtm_layout_active(&a->layout);
  if (!tab || !tab->root || tab->root->leaf)
    return;
  DtmPane *root = tab->root;
  if (!root->a || !root->b)
    return;

  float cx = (root->a->rect.x + root->a->rect.w + root->b->rect.x) * 0.5f;
  float cy = root->rect.y + root->rect.h * 0.5f;
  DtmInputEvent ev;
  memset(&ev, 0, sizeof ev);
  ev.type = DTM_INPUT_MOUSE_BUTTON;
  ev.button = 1;
  ev.pressed = true;
  ev.clicks = 1;
  ev.x = (int)cx;
  ev.y = (int)cy;
  app_handle_mouse(a, &ev);

  ev.type = DTM_INPUT_MOUSE_MOVE;
  ev.x = (int)(cx + root->rect.w * 0.2f);
  app_handle_mouse(a, &ev);

  ev.type = DTM_INPUT_MOUSE_BUTTON;
  ev.pressed = false;
  app_handle_mouse(a, &ev);

  if (tab->root->leaf)
    return;
  root = tab->root;
  DtmPane *src = root->a;
  DtmPane *dst = root->b;
  int sx = (int)(src->rect.x + src->rect.w * 0.5f);
  int sy = (int)(src->rect.y + src->rect.h * 0.5f);
  int tx = (int)(dst->rect.x + dst->rect.w * 0.5f);
  int ty = (int)(dst->rect.y + dst->rect.h * 0.25f);

  memset(&ev, 0, sizeof ev);
  ev.type = DTM_INPUT_MOUSE_BUTTON;
  ev.button = 1;
  ev.pressed = true;
  ev.mods = DTM_MOD_SUPER;
  ev.clicks = 1;
  ev.x = sx;
  ev.y = sy;
  app_handle_mouse(a, &ev);

  ev.type = DTM_INPUT_MOUSE_MOVE;
  ev.x = tx;
  ev.y = ty;
  app_handle_mouse(a, &ev);

  ev.type = DTM_INPUT_MOUSE_BUTTON;
  ev.pressed = false;
  app_handle_mouse(a, &ev);
  DTM_LOG("selftest: divider drag + pane move performed");
}


void app_selftest_tabsend(App *a) {
  if (!getenv("DTM_SELFTEST_TABSEND"))
    return;
  if (a->layout.ntabs < 3)
    return;
  dtm_layout_tab_select(&a->layout, 1);
  app_move_pane_to_tab(a, 0);
  app_move_pane_to_tab(a, 2);
  dtm_layout_tab_select(&a->layout, 0);
  DtmTab *tab = dtm_layout_active(&a->layout);
  if (tab && tab->active && tab->active->data)
    app_close_rt(a, tab->active->data);
  DTM_LOG("selftest: tabsend performed (tabs=%d)", a->layout.ntabs);
}

void app_selftest_manypanes(App *a) {
  if (!getenv("DTM_SELFTEST_MANYPANES"))
    return;
  DtmTab *tab = dtm_layout_active(&a->layout);
  if (!tab)
    return;
  for (int i = 0; i < 150; i++) {
    if (!app_split_pane(a, tab, tab->active,
                        (i & 1) ? DTM_SPLIT_Y : DTM_SPLIT_X, NULL))
      break;
  }
  DTM_LOG("selftest: manypanes total=%d", app_total_panes(a));
}

void app_selftest_cef2(App *a) {
  if (!getenv("DTM_DEMO_CEF2"))
    return;
  spawn_tab_spec(a, "cef:https://example.com");
  spawn_tab_spec(a, "cef:https://youtube.com");
  app_relayout(a);
  a->dirty = true;
  DTM_LOG("selftest: cef2 spawned (tabs=%d)", a->layout.ntabs);
}
