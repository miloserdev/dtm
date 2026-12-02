#include "app_internal.h"



void app_forward_key(App *a, const DtmInputEvent *ev) {
  PaneRt *rt = active_rt(a);
  if (!rt || !rt->view || !rt->view->vt->key) {
    a->mode = DTM_MODE_NORMAL;
    return;
  }
  bool handled =
      rt->view->vt->key(rt->view, ev->key, ev->mods, true, ev->repeat);
  if (!handled)
    return;
  bool printable = ((ev->key >= 0x20 && ev->key <= 0x7e) ||
                    (ev->key >= 0xa0 && ev->key <= 0xff)) &&
                   !(ev->mods & (DTM_MOD_CTRL | DTM_MOD_ALT | DTM_MOD_SUPER));
  if (printable)
    a->swallow_text = true;
  a->dirty = true;
}

void app_handle_key(App *a, const DtmInputEvent *ev) {
  if (!ev->pressed)
    return;

  if (a->cmd_active) {
    app_cmd_key(a, ev);
    return;
  }

  if (ev->key == XKB_KEY_Escape && a->drag_mode != DRAG_NONE) {
    drag_reset(a);
    app_update_cursor(a);
    a->dirty = true;
    return;
  }

  if (a->mode != DTM_MODE_NORMAL && ev->key == XKB_KEY_Escape) {
    a->mode = DTM_MODE_NORMAL;
    a->dirty = true;
    return;
  }

  DtmAction action;
  if (dtm_keys_action(&a->keys, a->mode, ev->key, ev->mods, &action)) {
    a->swallow_text = true;
    if (!ev->repeat || dtm_action_is_repeatable(&action))
      app_action(a, &action);
    return;
  }

  if (a->mode != DTM_MODE_NORMAL) {
    a->mode = DTM_MODE_NORMAL;
    a->dirty = true;
  }
  app_forward_key(a, ev);
}

PaneRt *pane_at(App *a, int x, int y) {
  DtmTab *tab = dtm_layout_active(&a->layout);
  if (!tab || !tab->root)
    return NULL;
  int total = count_leaf_panes(tab->root);
  DtmPane **stack = malloc(total ? (size_t)total * sizeof *stack : sizeof *stack);
  if (!stack)
    return NULL;
  int sp = 0;
  stack[sp++] = tab->root;
  PaneRt *result = NULL;
  while (sp > 0) {
    DtmPane *p = stack[--sp];
    if (p->leaf) {
      if (p->visible && p->data &&
          dtm_rect_contains(p->rect, (float)x, (float)y)) {
        result = p->data;
        break;
      }
    } else {
      if (p->b)
        stack[sp++] = p->b;
      if (p->a)
        stack[sp++] = p->a;
    }
  }
  free(stack);
  return result;
}

void focus_pane(App *a, PaneRt *rt) {
  if (!rt || !rt->tab || rt->tab != dtm_layout_active(&a->layout))
    return;
  DtmTab *tab = rt->tab;
  app_clear_tab_attention(tab);
  if (tab->active != rt->pane) {
    tab->active = rt->pane;
    a->zoom = false;
    app_relayout(a);
    app_update_title(a);
    a->dirty = true;
  }
}

bool tab_bar_click(App *a, int x, int y, uint8_t mods, int button) {
  int tabh = app_tab_bar_h(a);
  if (tabh <= 0 || y >= tabh)
    return false;
  float tabw = app_tab_width(a);
  float start = (float)a->cfg->padding;
  if (x < start)
    return true;
  int idx = (int)(((float)x - start + a->tab_scroll) / (tabw + 4.0f));
  if (idx >= 0 && idx < a->layout.ntabs) {
    if (mods & DTM_MOD_SUPER) {
      /* DWM: MOD+click on a tag sends the client there. */
      app_move_pane_to_tab(a, idx);
    } else if (button == 2) {
      /* DWM: middle-click on the title zooms. */
      DtmAction act = {.id = DTM_ACT_PANE_ZOOM};
      app_action(a, &act);
    } else {
      dtm_layout_tab_select(&a->layout, idx);
      app_clear_tab_attention(dtm_layout_active(&a->layout));
      a->zoom = false;
      app_relayout(a);
      app_update_title(a);
      a->dirty = true;
    }
  }
  return true;
}

void app_update_cursor(App *a) {
  if (!a->be || !a->be->set_cursor)
    return;
  DtmCursorKind kind = DTM_CURSOR_DEFAULT;
  if (a->drag_mode == DRAG_DIVIDER && a->drag_split) {
    kind = a->drag_split->axis == DTM_SPLIT_X ? DTM_CURSOR_EW : DTM_CURSOR_NS;
  } else if (a->drag_mode == DRAG_PANE) {
    kind = DTM_CURSOR_MOVE;
  } else if (!a->zoom) {
    DtmTab *tab = dtm_layout_active(&a->layout);
    DtmSplitAxis ax = DTM_SPLIT_X;
    if (tab &&
        dtm_layout_divider_at_ex(tab, (float)a->mouse_x, (float)a->mouse_y,
                                a->cfg->gap, app_gap_y(a), &ax))
      kind = ax == DTM_SPLIT_X ? DTM_CURSOR_EW : DTM_CURSOR_NS;
  }
  a->be->set_cursor(a->be, kind);
}

void app_capture_mouse(App *a, bool enabled) {
  if (a->be && a->be->capture_mouse)
    a->be->capture_mouse(a->be, enabled);
}

void drag_reset(App *a) {
  a->drag_mode = DRAG_NONE;
  a->drag_split = NULL;
  a->drag_pane = NULL;
  a->drop_target = NULL;
  a->mouse_down = false;
  app_capture_mouse(a, false);
}

void app_handle_mouse(App *a, const DtmInputEvent *ev) {
  if (a->cmd_active)
    return;
  a->mouse_x = ev->x;
  a->mouse_y = ev->y;

  if (ev->type == DTM_INPUT_MOUSE_MOVE) {
    if (a->drag_mode == DRAG_DIVIDER) {
      if (a->drag_split &&
          dtm_layout_drag_divider_ex(a->drag_split, (float)ev->x, (float)ev->y,
                                    a->cfg->gap, app_gap_y(a))) {
        app_relayout(a);
        a->dirty = true;
      }
      app_update_cursor(a);
      return;
    }
    if (a->drag_mode == DRAG_PANE) {
      PaneRt *target = pane_at(a, ev->x, ev->y);
      if (target && a->drag_pane && target->pane != a->drag_pane->pane) {
        a->drop_target = target->pane;
        a->drop_quad =
            dtm_layout_drop_quadrant(target->pane, (float)ev->x, (float)ev->y);
      } else {
        a->drop_target = NULL;
      }
      app_update_cursor(a);
      a->dirty = true;
      return;
    }
    if (a->mouse_view && a->mouse_view->vt->mouse) {
      a->mouse_view->vt->mouse(a->mouse_view, DTM_MOUSE_MOVE, a->mouse_button,
                               ev->x, ev->y, ev->mods, ev->clicks);
    }
    app_update_cursor(a);
    return;
  }

  if (ev->type == DTM_INPUT_MOUSE_BUTTON) {
    if (!ev->pressed) {
      if (a->drag_mode == DRAG_PANE) {
        PaneRt *target = pane_at(a, ev->x, ev->y);
        if (target && a->drag_pane && target->pane != a->drag_pane->pane)
          app_move_pane_drop(a, a->drag_pane, target->pane,
                             dtm_layout_drop_quadrant(target->pane, (float)ev->x,
                                                     (float)ev->y));
        drag_reset(a);
        app_update_cursor(a);
        a->dirty = true;
        return;
      }
      if (a->drag_mode == DRAG_DIVIDER) {
        drag_reset(a);
        app_update_cursor(a);
        a->dirty = true;
        return;
      }
      if (a->mouse_view) {
        DtmPaneView *view = a->mouse_view;
        a->mouse_view = NULL;
        a->mouse_down = false;
        app_capture_mouse(a, false);
        if (view->vt->mouse)
          view->vt->mouse(view, DTM_MOUSE_RELEASE, ev->button, ev->x, ev->y,
                          ev->mods, ev->clicks);
        app_update_cursor(a);
        a->dirty = true;
        return;
      }
      return;
    }

    if (tab_bar_click(a, ev->x, ev->y, ev->mods, ev->button))
      return;

    /* DWM: middle-click on the bar spawns a terminal. */
    if (ev->button == 2 && a->cfg->show_status_bar &&
        ev->y >= a->win_h - app_status_bar_h(a)) {
      DtmAction act = {.id = DTM_ACT_TAB_NEW};
      app_action(a, &act);
      return;
    }

    if (ev->button == 1) {
      DtmTab *tab = dtm_layout_active(&a->layout);
      DtmSplitAxis axis = DTM_SPLIT_X;
      DtmPane *split =
          tab ? dtm_layout_divider_at_ex(tab, (float)ev->x, (float)ev->y,
                                        a->cfg->gap, app_gap_y(a), &axis)
              : NULL;
      if (split) {
        a->drag_mode = DRAG_DIVIDER;
        a->drag_split = split;
        a->drag_axis = axis;
        a->mouse_down = true;
        app_capture_mouse(a, true);
        app_update_cursor(a);
        a->dirty = true;
        return;
      }
    }

    PaneRt *rt = pane_at(a, ev->x, ev->y);
    if (!rt)
      return;
    focus_pane(a, rt);

    /* DWM: MOD+Button3 resizes by dragging the pane's divider. */
    if (ev->button == 3 && (ev->mods & DTM_MOD_SUPER) && rt->pane->parent) {
      a->drag_mode = DRAG_DIVIDER;
      a->drag_split = rt->pane->parent;
      a->drag_axis = rt->pane->parent->axis;
      a->mouse_down = true;
      app_capture_mouse(a, true);
      app_update_cursor(a);
      a->dirty = true;
      return;
    }

    /* DWM: MOD+Button1 moves the pane (Alt kept as a fallback). */
    if (ev->button == 1 && (ev->mods & (DTM_MOD_ALT | DTM_MOD_SUPER))) {
      a->mouse_view = NULL;
      a->drag_mode = DRAG_PANE;
      a->drag_pane = rt;
      a->drop_target = NULL;
      a->mouse_down = true;
      app_capture_mouse(a, true);
      app_update_cursor(a);
      a->dirty = true;
      return;
    }

    if (rt->view && rt->view->vt->mouse) {
      a->mouse_view = rt->view;
      a->mouse_button = ev->button;
      a->mouse_down = true;
      app_capture_mouse(a, true);
      rt->view->vt->mouse(rt->view, DTM_MOUSE_PRESS, ev->button, ev->x, ev->y,
                          ev->mods, ev->clicks);
      a->dirty = true;
    }
    return;
  }

  if (ev->type == DTM_INPUT_MOUSE_WHEEL) {
    PaneRt *rt = pane_at(a, ev->x, ev->y);
    if (!rt || !rt->view || !rt->view->vt->scroll)
      return;
    int lines = (int)lroundf(ev->wheel_y * 3.0f);
    if (lines == 0 && ev->wheel_y != 0.0f)
      lines = ev->wheel_y > 0 ? 1 : -1;
    rt->view->vt->scroll(rt->view, lines, ev->x, ev->y);
    a->dirty = true;
  }
}

void app_handle_input(App *a, const DtmInputEvent *ev) {
  if (!a->cmd_active && ((ev->type == DTM_INPUT_KEY && ev->pressed) ||
                         ev->type == DTM_INPUT_TEXT)) {
    app_clear_tab_attention(dtm_layout_active(&a->layout));
  }
  switch (ev->type) {
  case DTM_INPUT_KEY:
    app_handle_key(a, ev);
    break;
  case DTM_INPUT_TEXT: {
    if (a->cmd_active) {
      if (a->swallow_text) {
        a->swallow_text = false;
      } else if (a->pal_mode != PAL_TEXT) {
        app_cmd_insert_text(a, ev->text);
      }
      break;
    }
    if (a->swallow_text) {
      a->swallow_text = false;
      break;
    }
    PaneRt *rt = active_rt(a);
    if (rt && rt->view && rt->view->vt->text) {
      rt->view->vt->text(rt->view, ev->text);
      a->dirty = true;
    }
    if (a->mode != DTM_MODE_NORMAL) {
      a->mode = DTM_MODE_NORMAL;
      a->dirty = true;
    }
    break;
  }
  case DTM_INPUT_MOUSE_MOVE:
  case DTM_INPUT_MOUSE_BUTTON:
  case DTM_INPUT_MOUSE_WHEEL:
    app_handle_mouse(a, ev);
    break;
  case DTM_INPUT_QUIT:
    a->running = false;
    break;
  default:
    break;
  }
}

