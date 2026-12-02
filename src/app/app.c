#include "app_internal.h"

#include "dtm/cef_browser.h"

static volatile sig_atomic_t g_quit;

void on_signal(int sig) {
  (void)sig;
  g_quit = 1;
}

void app_animate(App *a, double now) {
  double dt = now - a->last_frame;
  if (dt < 0.0)
    dt = 0.0;
  if (dt > 0.15)
    dt = 0.15;
  a->last_frame = now;
  a->blink_phase += dt * a->cfg->cursor_blink_rate;
  app_tab_scroll_update(a, dt);

  if (a->marquee_active) {
    if (a->marquee_hold > 0.0)
      a->marquee_hold -= dt;
    else
      a->marquee_pos += dt * 30.0;
  }

  PaneRt *rt = active_rt(a);
  if (!rt || !rt->view || !rt->view->vt->cursor_info)
    return;
  int row = 0, col = 0, style = 0;
  bool visible = false;
  if (!rt->view->vt->cursor_info(rt->view, &row, &col, &style, &visible))
    return;
  DtmPane *p = rt->pane;
  float tx = p->content.x + (float)col * (float)a->cell_w;
  float ty = p->content.y + (float)row * (float)a->cell_h;
  if (!a->cur_init) {
    a->cur_x = tx;
    a->cur_y = ty;
    a->cur_init = true;
  }
  float k =
      a->cfg->cursor_smooth ? dtm_clampf((float)(dt * 26.0), 0.0f, 1.0f) : 1.0f;
  float old_x = a->cur_x, old_y = a->cur_y;
  a->cur_x += (tx - a->cur_x) * k;
  a->cur_y += (ty - a->cur_y) * k;
  if (fabsf(a->cur_x - old_x) > 0.05f || fabsf(a->cur_y - old_y) > 0.05f)
    a->dirty = true;

  if (a->cfg->cursor_trail) {
    a->trail_x[a->trail_head] = a->cur_x;
    a->trail_y[a->trail_head] = a->cur_y;
    a->trail_head = (a->trail_head + 1) % 8;
  }
}

bool app_init(App *a, DtmConfig *cfg) {
  memset(a, 0, sizeof *a);
  a->cfg = cfg;
  a->start_time = dtm_now_sec();
  a->mode = DTM_MODE_NORMAL;
  dtm_layout_init(&a->layout);
  dtm_scene_init(&a->scene);
  dtm_views_init();
  app_load_themes(a);
  app_set_theme(a, cfg->theme_dark);

  a->be = dtm_backend_create(cfg);
  if (!a->be) {
    snprintf(a->err, sizeof a->err, "unknown backend '%s'", cfg->backend);
    return false;
  }
  if (!a->be->init(a->be, cfg, a->err, sizeof a->err))
    return false;

  dtm_cef_set_config(cfg);
  a->tty_keys = a->be->own_input || getenv("DTM_TTY_KEYS") != NULL;
  dtm_keys_init(&a->keys, cfg, a->tty_keys);

  if (!app_fonts_load(a, a->err, sizeof a->err))
    return false;

  if (!a->be->take_resize(a->be, &a->win_w, &a->win_h)) {
    a->win_w = cfg->width;
    a->win_h = cfg->height;
  }
  if (a->win_w <= 0)
    a->win_w = cfg->width;
  if (a->win_h <= 0)
    a->win_h = cfg->height;

  if (!spawn_tab_spec(a, cfg->greeting ? "greeting" : NULL)) {
    snprintf(a->err, sizeof a->err, "cannot create initial tab");
    return false;
  }

  const char *demo = getenv("DTM_DEMO");
  if (demo && *demo) {
    DtmTab *t2 = spawn_tab(a);
    if (t2) {
      snprintf(t2->title, sizeof t2->title, "split demo");
      app_split_pane(a, t2, t2->active, DTM_SPLIT_X, NULL);
    }
    DtmTab *t3 = spawn_tab(a);
    if (t3)
      snprintf(t3->title, sizeof t3->title, "third tab");
    if (getenv("DTM_DEMO_BELL")) {
      if (t2)
        t2->bell = true;
      if (t3)
        t3->activity = true;
    }
    if (t2) {
      int idx = dtm_layout_tab_index(&a->layout, t2);
      dtm_layout_tab_select(&a->layout, idx);
    }
  }

  const char *demo_image = getenv("DTM_DEMO_IMAGE");
  if (demo_image && *demo_image) {
    char spec[768];
    snprintf(spec, sizeof spec, "image:%s", demo_image);
    DtmTab *tab = dtm_layout_active(&a->layout);
    if (!tab || !tab->active ||
        !app_split_pane(a, tab, tab->active, DTM_SPLIT_X, spec))
      spawn_tab_spec(a, spec);
  }

  app_relayout(a);
  app_update_title(a);
  app_selftest_mouse(a);
  app_selftest_tabsend(a);
  app_selftest_manypanes(a);
  app_selftest_cef2(a);

  const char *selftest_cmd = getenv("DTM_SELFTEST_CMD");
  if (selftest_cmd && *selftest_cmd) {
    app_palette_open(a);
    app_palette_execute_line(a, selftest_cmd, selftest_cmd, NULL);
    DTM_LOG("selftest: command '%s'", selftest_cmd);
  }
  const char *demo_cmd = getenv("DTM_DEMO_CMD");
  if (demo_cmd && *demo_cmd) {
    app_palette_open(a);
    app_cmd_insert_text(a, demo_cmd);
    const char *tab = getenv("DTM_DEMO_TAB");
    if (tab && *tab) {
      int reps = atoi(tab);
      DtmInputEvent kev;
      memset(&kev, 0, sizeof kev);
      kev.type = DTM_INPUT_KEY;
      kev.pressed = true;
      kev.key = XKB_KEY_Tab;
      app_cmd_key(a, &kev);
      for (int i = 0; i < reps; i++) {
        kev.key = XKB_KEY_Down;
        app_cmd_key(a, &kev);
      }
    }
  }

  const char *selftest_palette = getenv("DTM_SELFTEST_PALETTE");
  if (selftest_palette) {
    app_palette_open(a);
    if (*selftest_palette)
      app_cmd_insert_text(a, selftest_palette);
    DTM_LOG("selftest palette: q=[%s] count=%d first=[%s:%s] sel=%d",
           a->cmd_line, a->pal_count,
           a->pal_count ? a->pal_items[0]->category : "",
           a->pal_count ? a->pal_items[0]->label : "", a->pal_sel);
    DtmInputEvent kev;
    memset(&kev, 0, sizeof kev);
    kev.type = DTM_INPUT_KEY;
    kev.pressed = true;
    kev.key = XKB_KEY_Down;
    app_cmd_key(a, &kev);
    if (a->pal_count > 0)
      DTM_LOG("selftest palette nav: sel=%d item=[%s:%s]", a->pal_sel,
             a->pal_items[a->pal_sel]->category,
             a->pal_items[a->pal_sel]->label);
    if (getenv("DTM_SELFTEST_PALETTE_RUN")) {
      DtmInputEvent enter;
      memset(&enter, 0, sizeof enter);
      enter.type = DTM_INPUT_KEY;
      enter.pressed = true;
      enter.key = XKB_KEY_Return;
      app_cmd_key(a, &enter);
      DTM_LOG("selftest palette run: palette=%d mode=%d line=[%s] text=[%s]",
             a->palette_active, a->pal_mode, a->cmd_line, a->pal_text);
      if (a->cmd_active)
        app_palette_close(a);
    } else {
      app_palette_close(a);
    }
  }

  const char *demo_palette = getenv("DTM_DEMO_PALETTE");
  if (demo_palette) {
    app_palette_open(a);
    if (*demo_palette)
      app_cmd_insert_text(a, demo_palette);
  }

  a->marquee_hold = 1.0;
  a->last_frame = dtm_now_sec();
  a->running = true;
  a->dirty = true;
  return true;
}

void app_shutdown(App *a) {
  if (a->be)
    app_capture_mouse(a, false);
  int total = app_total_panes(a);
  DtmPane **stack = malloc(total ? (size_t)total * sizeof *stack : sizeof *stack);
  for (int i = 0; i < a->layout.ntabs && stack; i++) {
    int sp = 0;
    if (a->layout.tabs[i]->root)
      stack[sp++] = a->layout.tabs[i]->root;
    while (sp > 0) {
      DtmPane *p = stack[--sp];
      if (p->leaf) {
        if (p->data) {
          app_free_rt(a, p->data);
          p->data = NULL;
        }
      } else {
        if (p->b)
          stack[sp++] = p->b;
        if (p->a)
          stack[sp++] = p->a;
      }
    }
  }
  free(stack);
  dtm_layout_free(&a->layout);
  dtm_keys_free(&a->keys);
  dtm_scene_free(&a->scene);
  if (a->be)
    dtm_backend_destroy(a->be);
  if (a->font)
    dtm_font_destroy(a->font);
  if (a->ui_font)
    dtm_font_destroy(a->ui_font);
  dtm_font_global_fini();
  a->be = NULL;
  a->font = NULL;
  a->ui_font = NULL;
}

int dtm_app_run(DtmConfig *cfg) {
  App app;
  if (!app_init(&app, cfg)) {
    DTM_ERR("%s", app.err[0] ? app.err : "initialization failed");
    app_shutdown(&app);
    return 1;
  }

  signal(SIGINT, on_signal);
  signal(SIGTERM, on_signal);
  signal(SIGHUP, on_signal);
  signal(SIGPIPE, SIG_IGN);
  signal(SIGCHLD, SIG_IGN);

  int wait_ms = 16;

  while (app.running && !g_quit) {
#ifdef DTM_HAVE_CEF
    dtm_cef_pump();
#endif
    app.be->wait(app.be, wait_ms);

    DtmInputEvent evs[64];
    int n = app.be->poll_input(app.be, evs, 64);
    for (int i = 0; i < n; i++)
      app_handle_input(&app, &evs[i]);
    app.swallow_text = false;

    app_poll_ptys(&app);

    int w, h;
    if (app.be->take_resize(app.be, &w, &h) &&
        (w != app.win_w || h != app.win_h) && w > 0 && h > 0) {
      app.win_w = w;
      app.win_h = h;
      app_relayout(&app);
      app.dirty = true;
    }

    double now = dtm_now_sec();
    app_animate(&app, now);

    uint64_t now_ms = dtm_now_ms();
    if (now_ms - app.last_cfg_check > 250) {
      app.last_cfg_check = now_ms;
      if (dtm_config_changed(cfg)) {
        char err[320] = {0};
        bool ok = dtm_config_reload(cfg, err, sizeof err);
        bool font_ok = true;
        if (!ok) {
          DTM_WARN("config reload failed: %s", err);
          snprintf(app.status_msg, sizeof app.status_msg, "config error: %s",
                   err);
          dtm_config_reset_fallback(cfg);
        }
        dtm_keys_free(&app.keys);
        dtm_keys_init(&app.keys, cfg, app.tty_keys);
        app_load_themes(&app);
        app_set_theme(&app, cfg->theme_dark);
        if (!app_fonts_load(&app, err, sizeof err)) {
          DTM_WARN("font reload failed: %s", err);
          font_ok = false;
          snprintf(app.status_msg, sizeof app.status_msg, "font error: %s",
                   err);
        }
        if (app.be->set_opacity)
          app.be->set_opacity(app.be, cfg->opacity);
        if (app.be->set_blur)
          app.be->set_blur(app.be, cfg->blur);
        app_relayout(&app);
        app.dirty = true;
        if (ok && font_ok) {
          app.status_msg[0] = '\0';
          DTM_LOG("config reloaded");
        }
      }
    }

    bool animated = cfg->cursor_blink || cfg->glow > 0.0f ||
                    cfg->status_animation || cfg->tab_marquee ||
                    cfg->cursor_trail;
    {
      DtmTab *at = dtm_layout_active(&app.layout);
      PaneRt *art = at && at->active ? at->active->data : NULL;
      if (art && art->view && art->view->vt->animated)
        animated = true;
    }
    double ambient_interval =
        animated && app.be->present_interval > 0.0f
            ? (double)app.be->present_interval
            : 1.0;
    double interval;
    if (app.dirty)
      interval = (double)app.be->min_interval;
    else if (app.marquee_active && app.marquee_hold <= 0.0)
      interval = 1.0 / 30.0;
    else
      interval = ambient_interval;
    if (now - app.last_present >= interval) {
      app_build_scene(&app);
      app.be->present(app.be, &app.scene);
      app.dirty = false;
      app.last_present = now;
    }
  }

#ifdef DTM_HAVE_CEF
  dtm_cef_shutdown();
#endif
  app_shutdown(&app);
  return 0;
}

