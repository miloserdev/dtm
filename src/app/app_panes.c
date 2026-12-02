#include "app_internal.h"

PaneRt *active_rt(App *a) {
  DtmTab *tab = dtm_layout_active(&a->layout);
  if (!tab || !tab->active || !tab->active->data)
    return NULL;
  return tab->active->data;
}

const char *view_display_name(PaneRt *rt) {
  if (!rt)
    return "view";
  if (rt->name[0])
    return rt->name;
  if (rt->view && rt->view->vt->title) {
    const char *t = rt->view->vt->title(rt->view);
    if (t && *t)
      return t;
  }
  return "view";
}

void host_redraw(void *user) {
  PaneRt *rt = user;
  if (rt && rt->app)
    rt->app->dirty = true;
}

void host_activity(void *user) {
  PaneRt *rt = user;
  if (!rt || !rt->app || !rt->tab)
    return;
  App *a = rt->app;
  DtmTab *active = dtm_layout_active(&a->layout);
  if (rt->tab != active || rt->tab->active != rt->pane)
    rt->tab->activity = true;
}

void app_clear_tab_attention(DtmTab *tab) {
  if (!tab)
    return;
  tab->bell = false;
  tab->activity = false;
}

void rt_title(void *user, const char *title) {
  PaneRt *rt = user;
  if (!rt || !rt->app)
    return;
  App *a = rt->app;
  snprintf(rt->tab->title, sizeof rt->tab->title, "%s",
           title && *title ? title : "shell");
  if (rt->tab == dtm_layout_active(&a->layout) && rt->tab->active == rt->pane) {
    if (a->be->set_title)
      a->be->set_title(a->be, rt->tab->title);
  }
}

void rt_bell(void *user) {
  PaneRt *rt = user;
  if (!rt || !rt->app)
    return;
  if (rt->tab)
    rt->tab->bell = true;
  if (rt->app->be->bell)
    rt->app->be->bell(rt->app->be);
}

bool host_clip_get(void *user, char *buf, size_t cap) {
  PaneRt *rt = user;
  if (!rt || !rt->app || !rt->app->be->clipboard_get)
    return false;
  return rt->app->be->clipboard_get(rt->app->be, buf, cap);
}

bool host_clip_set(void *user, const char *text) {
  PaneRt *rt = user;
  if (!rt || !rt->app || !rt->app->be->clipboard_set)
    return false;
  return rt->app->be->clipboard_set(rt->app->be, text);
}

void host_open_view(void *user, const char *spec) {
  PaneRt *rt = user;
  if (!rt || !rt->app || !spec || !*spec)
    return;
  DtmPane *leaf = rt->pane;
  if (!leaf || !rt->tab)
    return;
  /* Split beside the current pane: side-by-side when wide, stacked when
   * the pane is taller than it is wide. */
  DtmSplitAxis axis = leaf->content.h > leaf->content.w ? DTM_SPLIT_Y
                                                       : DTM_SPLIT_X;
  DTM_LOG("host_open_view: split %s axis=%d", spec, (int)axis);
  if (!app_split_pane(rt->app, rt->tab, leaf, axis, spec)) {
    snprintf(rt->app->status_msg, sizeof rt->app->status_msg,
             "cannot open %s", spec);
    return;
  }
  rt->app->zoom = false;
  app_relayout(rt->app);
  app_update_title(rt->app);
  rt->app->dirty = true;
}

void host_replace(void *user, const char *spec) {
  PaneRt *rt = user;
  if (!rt || !rt->app)
    return;
  char type[24];
  const char *arg = NULL;
  if (!spec || !*spec)
    spec = "terminal";
  if (!dtm_view_parse_spec(spec, type, sizeof type, &arg))
    return;
  app_change_view(rt->app, rt, type, arg);
}

void app_free_rt(App *a, PaneRt *rt) {
  (void)a;
  if (!rt)
    return;
  if (rt->app) {
    if (rt->app->drag_mode != DRAG_NONE)
      drag_reset(rt->app);
    if (rt->app->mouse_view == rt->view) {
      rt->app->mouse_view = NULL;
      app_capture_mouse(rt->app, false);
    }
  }
  if (rt->view)
    rt->view->vt->destroy(rt->view);
  free(rt);
}

bool app_change_view(App *a, PaneRt *rt, const char *type,
                            const char *arg) {
  if (!a || !rt || !type || !*type)
    return false;
  char err[256] = {0};
  DtmPaneView *next =
      dtm_view_create(type, arg, &rt->host, a->cfg, err, sizeof err);
  if (!next) {
    snprintf(a->status_msg, sizeof a->status_msg, "view change failed: %s",
             err[0] ? err : type);
    DTM_WARN("view change failed: %s", err[0] ? err : type);
    return false;
  }
  if (a->mouse_view == rt->view) {
    a->mouse_view = NULL;
    app_capture_mouse(a, false);
  }
  if (a->drag_mode != DRAG_NONE)
    drag_reset(a);
  if (rt->view)
    rt->view->vt->destroy(rt->view);
  rt->view = next;
  app_relayout(a);
  app_update_title(a);
  a->dirty = true;
  snprintf(a->status_msg, sizeof a->status_msg, "view changed: %s%s%s", type,
           arg && *arg ? " " : "", arg ? arg : "");
  DTM_LOG("view changed to %s%s%s", type, arg && *arg ? " " : "",
         arg ? arg : "");
  return true;
}

PaneRt *spawn_view_rt(App *a, DtmTab *tab, DtmPane *pane,
                             const char *spec) {
  PaneRt *rt = calloc(1, sizeof *rt);
  if (!rt)
    return NULL;
  rt->app = a;
  rt->tab = tab;
  rt->pane = pane;
  rt->host.user = rt;
  rt->host.redraw = host_redraw;
  rt->host.activity = host_activity;
  rt->host.title = rt_title;
  rt->host.bell = rt_bell;
  rt->host.clipboard_get = host_clip_get;
  rt->host.clipboard_set = host_clip_set;
  rt->host.open_view = host_open_view;
  rt->host.replace = host_replace;

  char type[24];
  const char *arg = NULL;
  char err[256] = {0};
  if (!dtm_view_parse_spec(spec, type, sizeof type, &arg)) {
    DTM_ERR("bad pane spec '%s'", spec ? spec : "");
    free(rt);
    return NULL;
  }
  dtm_views_init();
  rt->view = dtm_view_create(type, arg, &rt->host, a->cfg, err, sizeof err);
  if (!rt->view) {
    DTM_ERR("pane '%s': %s", type, err[0] ? err : "failed");
    free(rt);
    return NULL;
  }
  pane->data = rt;

  const char *title =
      rt->view->vt->title ? rt->view->vt->title(rt->view) : NULL;
  if (title && *title)
    snprintf(tab->title, sizeof tab->title, "%s", title);
  return rt;
}

int app_total_panes(App *a) {
  int n = 0;
  for (int i = 0; i < a->layout.ntabs; i++)
    n += count_leaf_panes(a->layout.tabs[i]->root);
  return n;
}

DtmTab *spawn_tab_spec(App *a, const char *spec) {
  DtmTab *tab = dtm_layout_tab_new(&a->layout);
  if (!tab)
    return NULL;
  if (!spawn_view_rt(a, tab, tab->root, spec)) {
    int idx = dtm_layout_tab_index(&a->layout, tab);
    if (idx >= 0)
      dtm_layout_tab_close(&a->layout, idx);
    return NULL;
  }
  return tab;
}

DtmTab *spawn_tab(App *a) { return spawn_tab_spec(a, NULL); }

DtmPane *app_split_pane(App *a, DtmTab *tab, DtmPane *leaf,
                              DtmSplitAxis axis, const char *spec) {
  if (!tab || !leaf)
    return NULL;
  PaneRt *old_rt = leaf->data;
  DtmPane *np = dtm_layout_split(tab, leaf, axis);
  if (!np)
    return NULL;
  /* The old pane's data moved into the first child. */
  if (old_rt)
    old_rt->pane = leaf->a;
  if (!spawn_view_rt(a, tab, np, spec)) {
    DtmPane *unused = NULL;
    dtm_layout_close_pane(&a->layout, tab, np, &unused);
    app_relayout(a);
    a->dirty = true;
    return NULL;
  }
  return np;
}

void app_update_title(App *a) {
  DtmTab *tab = dtm_layout_active(&a->layout);
  const char *title = (tab && tab->title[0]) ? tab->title : a->cfg->title;
  if (a->be->set_title)
    a->be->set_title(a->be, title);
}

void relayout_leaf(DtmPane *p, void *user) {
  App *a = user;
  if (!p->visible || !p->data)
    return;
  PaneRt *rt = p->data;
  int half = app_view_name_h(a) / 2;
  if (half > 0 && p->content.h > (float)(half + 8)) {
    p->content.y += (float)half;
    p->content.h -= (float)half;
  }
  if (rt->view && rt->view->vt->layout)
    rt->view->vt->layout(rt->view, p->content, a->cell_w, a->cell_h);
}

void app_relayout(App *a) {
  DtmTab *tab = dtm_layout_active(&a->layout);
  if (!tab || !tab->root || a->win_w <= 0 || a->win_h <= 0)
    return;

  int pad = a->cfg->padding;
  int tabh = app_tab_bar_h(a);
  int nameh = app_view_name_h(a);
  int half = nameh / 2;
  int top = pad + (tabh > 0 ? tabh + 4 : 0) + half;
  int status_h = app_status_bar_h(a);
  float w = (float)(a->win_w - pad * 2);
  float bottom =
      (float)(a->win_h - status_h) - (status_h > 0 ? 0.0f : (float)pad);
  float h = bottom - (float)top;
  if (w < 10.0f)
    w = 10.0f;
  if (h < 10.0f)
    h = 10.0f;
  DtmRect area = {(float)pad, (float)top, w, h};

  DtmPane *zoom = a->zoom ? tab->active : NULL;
  int gap_y = app_gap_y(a);
  dtm_layout_compute_ex(tab, area, a->cfg->gap, gap_y, a->cfg->border_width,
                       zoom);
  dtm_layout_each_leaf(tab, relayout_leaf, a);
}

int count_leaf_panes(DtmPane *p) {
  if (!p)
    return 0;
  if (p->leaf)
    return 1;
  return count_leaf_panes(p->a) + count_leaf_panes(p->b);
}

int active_pane_number(DtmTab *tab) {
  if (!tab || !tab->root)
    return 0;
  int total = count_leaf_panes(tab->root);
  DtmPane **stack = malloc(total ? (size_t)total * sizeof *stack : sizeof *stack);
  if (!stack)
    return 0;
  int sp = 0;
  int idx = 0;
  stack[sp++] = tab->root;
  int result = 0;
  while (sp > 0) {
    DtmPane *p = stack[--sp];
    if (p->leaf) {
      idx++;
      if (p == tab->active) {
        result = idx;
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

void app_paste(App *a) {
  PaneRt *rt = active_rt(a);
  if (!rt || !rt->view || !rt->view->vt->paste)
    return;
  size_t cap = 1u << 20;
  char *buf = malloc(cap);
  if (!buf)
    return;
  if (!a->be->clipboard_get || !a->be->clipboard_get(a->be, buf, cap)) {
    free(buf);
    return;
  }
  rt->view->vt->paste(rt->view, buf);
  free(buf);
  a->dirty = true;
}

bool app_move_pane_drop(App *a, PaneRt *src, DtmPane *dst, int quad) {
  if (!src || !dst || !src->pane || src->pane == dst)
    return false;
  PaneRt *dst_rt = dst->data;
  DtmSplitAxis axis = (quad == 0 || quad == 2) ? DTM_SPLIT_X : DTM_SPLIT_Y;
  bool new_on_a = (quad == 0 || quad == 1);
  DtmPane *fresh =
      dtm_layout_move(&a->layout, src->pane, dst, axis, new_on_a, NULL);
  if (!fresh) {
    DTM_WARN("pane move failed");
    return false;
  }
  src->pane = fresh;
  src->tab = dtm_layout_active(&a->layout);
  if (dst_rt) {
    dst_rt->pane = dst->a && dst->a->data == dst_rt ? dst->a : dst->b;
    dst_rt->tab = src->tab;
  }
  a->zoom = false;
  app_relayout(a);
  app_update_title(a);
  a->dirty = true;
  DTM_LOG("action: move pane to %s",
         new_on_a ? (axis == DTM_SPLIT_X ? "left" : "top")
                  : (axis == DTM_SPLIT_X ? "right" : "bottom"));
  return true;
}

bool app_move_pane_to_tab(App *a, int dest_idx) {
  DtmTab *src_tab = dtm_layout_active(&a->layout);
  if (!src_tab || !src_tab->active || !src_tab->active->data)
    return false;
  PaneRt *rt = src_tab->active->data;

  if (dest_idx < 0)
    return false;
  /* DWM-style: tags 1..N always exist, so create missing tabs. */
  while (dest_idx >= a->layout.ntabs && a->layout.ntabs < 32) {
    if (!dtm_layout_tab_new(&a->layout))
      return false;
  }
  if (dest_idx >= a->layout.ntabs)
    return false;
  DtmTab *dest = a->layout.tabs[dest_idx];
  if (dest == src_tab) {
    dtm_layout_tab_select(&a->layout, dest_idx);
    return true;
  }

  /* Prepare the destination slot before detaching, so a failure cannot
     strand the pane. Splitting moves the old active pane's identity into
     its first child; keep its PaneRt.pane pointer in sync. */
  DtmPane *old_active = dest->active;
  PaneRt *old_rt = old_active ? old_active->data : NULL;
  DtmPane *slot = NULL;
  if (dest->root && dest->root->leaf && !dest->root->data) {
    slot = dest->root;
  } else {
    slot = dtm_layout_split(dest, old_active, DTM_SPLIT_X);
    if (slot && old_rt)
      old_rt->pane = old_active->a;
  }
  if (!slot) {
    DTM_WARN("tab send: cannot allocate destination slot");
    return false;
  }

  DtmPane *new_active = NULL;
  void *data = dtm_layout_close_pane(&a->layout, src_tab, src_tab->active,
                                    &new_active);
  if (data != rt)
    return false;

  slot->data = rt;
  rt->pane = slot;
  rt->tab = dest;
  dest->active = slot;

  if (!src_tab->root) {
    int si = dtm_layout_tab_index(&a->layout, src_tab);
    if (si >= 0)
      dtm_layout_tab_close(&a->layout, si);
  }
  dtm_layout_tab_select(&a->layout, dtm_layout_tab_index(&a->layout, dest));
  a->zoom = false;
  app_relayout(a);
  app_update_title(a);
  a->dirty = true;
  DTM_LOG("action: moved pane to tab %d", dest_idx + 1);
  return true;
}

void app_close_rt(App *a, PaneRt *rt) {
  if (!rt)
    return;
  DtmTab *tab = rt->tab;
  DtmPane *pane = rt->pane;
  int idx = dtm_layout_tab_index(&a->layout, tab);
  if (idx < 0) {
    app_free_rt(a, rt);
    return;
  }

  DtmPane *new_active = NULL;
  void *data = dtm_layout_close_pane(&a->layout, tab, pane, &new_active);
  if (data)
    app_free_rt(a, data);

  if (!tab->root) {
    dtm_layout_tab_close(&a->layout, idx);
    a->zoom = false;
    if (a->layout.ntabs == 0) {
      a->running = false;
      return;
    }
  }
  app_relayout(a);
  app_update_title(a);
  a->dirty = true;
}

typedef struct {
  struct pollfd *fds;
  PaneRt **rts;
  int n;
} PollCtx;

typedef struct {
  PaneRt **rts;
  int n;
} DeadCtx;

void count_view_fds(App *a, PaneRt *rt, void *user) {
  (void)a;
  int *n = user;
  if (rt->view && rt->view->vt->fd && rt->view->vt->fd(rt->view) >= 0)
    (*n)++;
}

void collect_view(App *a, PaneRt *rt, void *user) {
  (void)a;
  PollCtx *ctx = user;
  if (!rt->view || !rt->view->vt->fd)
    return;
  int fd = rt->view->vt->fd(rt->view);
  if (fd < 0)
    return;
  ctx->fds[ctx->n].fd = fd;
  ctx->fds[ctx->n].events = POLLIN;
  ctx->fds[ctx->n].revents = 0;
  ctx->rts[ctx->n] = rt;
  ctx->n++;
}

void pump_view(App *a, PaneRt *rt, void *user) {
  (void)a;
  (void)user;
  if (rt->view && rt->view->vt->pump)
    rt->view->vt->pump(rt->view);
}

void flush_view(App *a, PaneRt *rt, void *user) {
  (void)a;
  (void)user;
  if (rt->view && rt->view->vt->flush)
    rt->view->vt->flush(rt->view);
}

void check_dead(App *a, PaneRt *rt, void *user) {
  (void)a;
  DeadCtx *ctx = user;
  if (rt->view && rt->view->vt->dead && rt->view->vt->dead(rt->view))
    ctx->rts[ctx->n++] = rt;
}

void each_pane_in(DtmPane *p, App *a, void (*fn)(App *, PaneRt *, void *),
                         void *user) {
  if (!p)
    return;
  if (p->leaf) {
    if (p->data)
      fn(a, p->data, user);
    return;
  }
  each_pane_in(p->a, a, fn, user);
  each_pane_in(p->b, a, fn, user);
}

void each_pane(App *a, void (*fn)(App *, PaneRt *, void *), void *user) {
  for (int i = 0; i < a->layout.ntabs; i++)
    each_pane_in(a->layout.tabs[i]->root, a, fn, user);
}

void app_poll_ptys(App *a) {
  int nfds = 0;
  each_pane(a, count_view_fds, &nfds);
  if (nfds > 0) {
    PollCtx ctx;
    memset(&ctx, 0, sizeof ctx);
    ctx.fds = malloc((size_t)nfds * sizeof *ctx.fds);
    ctx.rts = malloc((size_t)nfds * sizeof *ctx.rts);
    if (ctx.fds && ctx.rts) {
      each_pane(a, collect_view, &ctx);
      if (ctx.n > 0)
        poll(ctx.fds, (nfds_t)ctx.n, 0);
      for (int i = 0; i < ctx.n; i++) {
        if (!(ctx.fds[i].revents & (POLLIN | POLLHUP | POLLERR)))
          continue;
        pump_view(a, ctx.rts[i], NULL);
      }
    }
    free(ctx.fds);
    free(ctx.rts);
  }

  each_pane(a, flush_view, NULL);

  int total = app_total_panes(a);
  DeadCtx dead;
  memset(&dead, 0, sizeof dead);
  dead.rts = malloc(total ? (size_t)total * sizeof *dead.rts
                         : sizeof *dead.rts);
  if (dead.rts) {
    each_pane(a, check_dead, &dead);
    for (int i = 0; i < dead.n; i++)
      app_close_rt(a, dead.rts[i]);
    free(dead.rts);
  }
}

