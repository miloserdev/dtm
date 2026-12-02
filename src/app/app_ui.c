#include "app_internal.h"

int app_tab_bar_h(App *a) {
  return a->cfg->show_tab_bar ? a->cfg->tab_bar_height : 0;
}

int app_status_bar_h(App *a) {
  return a->cfg->show_status_bar ? a->cfg->status_bar_height : 0;
}

int app_view_name_h(App *a) {
  if (!a->cfg->show_view_names || a->ui_h <= 0)
    return 0;
  return a->ui_h + 4;
}

int app_gap_y(App *a) { return a->cfg->gap + app_view_name_h(a) / 2; }

float app_tab_width(App *a) {
  float tabw = (float)a->cfg->tab_width;
  return tabw < 120.0f ? 120.0f : tabw;
}

void app_tab_scroll_update(App *a, double dt) {
  if (!a->cfg->show_tab_bar || a->layout.ntabs <= 0 || a->win_w <= 0)
    return;
  float vx = (float)a->cfg->padding;
  float vw = (float)a->win_w - vx * 2.0f;
  if (vw < 1.0f)
    vw = 1.0f;
  float tabw = app_tab_width(a);
  float step = tabw + 4.0f;
  float total = (float)a->layout.ntabs * step;
  float max_scroll = fmaxf(0.0f, total - vw);
  int idx = a->layout.active;
  if (idx < 0 || idx >= a->layout.ntabs)
    idx = 0;
  float left = (float)idx * step;
  float right = left + tabw;
  float target = a->tab_scroll;
  if (left < target)
    target = left;
  else if (right > target + vw)
    target = right - vw;
  target = dtm_clampf(target, 0.0f, max_scroll);
  float diff = target - a->tab_scroll;
  if (fabsf(diff) < 0.05f) {
    a->tab_scroll = target;
  } else {
    float k = 1.0f - expf(-(float)dt * 12.0f);
    a->tab_scroll += diff * k;
    a->dirty = true;
  }
}

int ui_advance(App *a, uint32_t cp, bool bold) {
  int adv = dtm_font_advance(a->ui_font, cp, bold, false);
  if (adv <= 0)
    adv = a->ui_w;
  if (adv <= 0)
    adv = 1;
  return adv;
}

float draw_text(App *a, DtmScene *scene, float x, float y,
                       const char *text, DtmColor color, bool bold) {
  int len = (int)strlen(text);
  int off = 0;
  while (off < len) {
    uint32_t cp;
    int adv = dtm_utf8_decode(text + off, len - off, &cp);
    if (adv <= 0)
      break;
    off += adv;

    int width = ui_advance(a, cp, bold);
    DtmRect r = {x, y, (float)width, (float)a->ui_h};
    dtm_scene_glyph(scene, r, cp, color, bold, false, 0.0f, a->ui_font);
    x += (float)width;
  }
  return x;
}

void draw_border(App *a, PaneRt *rt, bool active) {
  DtmPane *p = rt->pane;
  DtmRect r = p->rect;
  DtmConfig *cfg = a->cfg;
  int bw = cfg->border_width;
  if (bw <= 0 && !active)
    return;

  if (active && cfg->glow > 0.0f) {
    float pulse = 0.75f + 0.25f * sinf((float)dtm_now_sec() * 2.4f);
    for (int k = 3; k >= 1; k--) {
      float pad = (float)k * 2.0f;
      DtmRect g = {r.x - pad, r.y - pad, r.w + pad * 2.0f, r.h + pad * 2.0f};
      DtmColor col = dtm_color_alpha(cfg->border_active,
                                   cfg->glow * 0.05f * (float)(4 - k) * pulse);
      dtm_scene_rect(&a->scene, (DtmRect){g.x, g.y, g.w, 1.0f}, col);
      dtm_scene_rect(&a->scene, (DtmRect){g.x, g.y + g.h - 1.0f, g.w, 1.0f}, col);
      dtm_scene_rect(&a->scene, (DtmRect){g.x, g.y, 1.0f, g.h}, col);
      dtm_scene_rect(&a->scene, (DtmRect){g.x + g.w - 1.0f, g.y, 1.0f, g.h}, col);
    }
  }

  if (bw <= 0)
    return;
  DtmColor col = active ? cfg->border_active : cfg->border;
  float bwf = (float)bw;
  dtm_scene_rect(&a->scene, (DtmRect){r.x, r.y, r.w, bwf}, col);
  dtm_scene_rect(&a->scene, (DtmRect){r.x, r.y + r.h - bwf, r.w, bwf}, col);
  dtm_scene_rect(&a->scene, (DtmRect){r.x, r.y, bwf, r.h}, col);
  dtm_scene_rect(&a->scene, (DtmRect){r.x + r.w - bwf, r.y, bwf, r.h}, col);
}

void draw_cursor(App *a, PaneRt *rt) {
  if (a->cmd_active)
    return;
  DtmPane *p = rt->pane;
  if (!rt->view || !p->visible)
    return;
  DtmTab *tab = dtm_layout_active(&a->layout);
  if (!tab || tab->active != p)
    return;
  int row = 0, col = 0, style = 0;
  bool visible = false;
  if (!rt->view->vt->cursor_info ||
      !rt->view->vt->cursor_info(rt->view, &row, &col, &style, &visible) ||
      !visible)
    return;

  float x = a->cur_x;
  float y = a->cur_y;
  float maxx = p->content.x + p->content.w - (float)a->cell_w;
  float maxy = p->content.y + p->content.h - (float)a->cell_h;
  if (x > maxx)
    x = maxx;
  if (y > maxy)
    y = maxy;
  if (x < p->content.x)
    x = p->content.x;
  if (y < p->content.y)
    y = p->content.y;

  float alpha = 1.0f;
  if (a->cfg->cursor_blink) {
    float ph = (float)(a->blink_phase * 2.0 * M_PI);
    alpha = 0.25f + 0.75f * (0.5f + 0.5f * cosf(ph));
  }

  if (a->cfg->cursor_trail) {
    for (int i = 0; i < 8; i++) {
      int idx = (a->trail_head + i) % 8;
      if (a->trail_x[idx] == 0.0f && a->trail_y[idx] == 0.0f)
        continue;
      float ta = alpha * 0.06f * (float)i;
      DtmColor colr = dtm_color_alpha(a->cfg->cursor, ta);
      dtm_scene_rect(&a->scene,
                    (DtmRect){a->trail_x[idx], a->trail_y[idx], (float)a->cell_w,
                             (float)a->cell_h},
                    colr);
    }
  }

  DtmColor colr = dtm_color_alpha(a->cfg->cursor, alpha * 0.85f);
  float w = (float)a->cell_w;
  float h = (float)a->cell_h;
  if (style == 1) {
    w = (float)a->cell_w * 0.16f;
    if (w < 2.0f)
      w = 2.0f;
  } else if (style == 2) {
    h = (float)a->cell_h * 0.14f;
    if (h < 2.0f)
      h = 2.0f;
    y += (float)a->cell_h - h;
  }

  if (a->cfg->glow > 0.0f) {
    float pulse = 0.7f + 0.3f * sinf((float)dtm_now_sec() * 3.0f);
    for (int i = 1; i <= 3; i++) {
      float pad = (float)i * 2.0f;
      DtmColor g = dtm_color_alpha(a->cfg->cursor,
                                 a->cfg->glow * 0.10f * pulse / (float)i);
      dtm_scene_rect(&a->scene,
                    (DtmRect){x - pad, y - pad, w + pad * 2.0f, h + pad * 2.0f},
                    g);
    }
  }

  dtm_scene_rect(&a->scene, (DtmRect){x, y, w, h}, colr);
}

void draw_tab_bar(App *a) {
  DtmConfig *cfg = a->cfg;
  DtmTheme *th = &cfg->theme;
  int tabh = app_tab_bar_h(a);
  if (tabh <= 0 || a->layout.ntabs <= 0) {
    a->marquee_active = false;
    return;
  }
  bool marquee_any = false;

  dtm_scene_rect(&a->scene, (DtmRect){0.0f, 0.0f, (float)a->win_w, (float)tabh},
                th->tabbar_bg);

  float tabw = app_tab_width(a);
  float vx = (float)cfg->padding;
  float vw = (float)a->win_w - vx * 2.0f;
  if (vw < 1.0f)
    vw = 1.0f;
  dtm_scene_clip(&a->scene, (DtmRect){vx, 0.0f, vw, (float)tabh});
  float x = vx - a->tab_scroll;
  float text_h = (float)a->ui_h;
  float ty = ((float)tabh - text_h) * 0.5f;
  if (ty < 0.0f)
    ty = 0.0f;

  for (int i = 0; i < a->layout.ntabs; i++) {
    DtmTab *tab = a->layout.tabs[i];
    bool active = (i == a->layout.active);
    DtmRect tab_rect = {x, 4.0f, tabw, (float)tabh - 8.0f};
    if (tab_rect.h < 2.0f)
      tab_rect.h = 2.0f;

    if (active) {
      dtm_scene_rect(&a->scene, tab_rect, th->tab_active_bg);
      dtm_scene_rect(&a->scene, (DtmRect){x, 4.0f, tabw, 2.0f},
                    th->tab_active_border);
    } else {
      dtm_scene_rect(&a->scene, tab_rect, th->tab_inactive_bg);
    }

    char idx[16];
    snprintf(idx, sizeof idx, "%d ", i + 1);
    DtmColor tc = active ? th->tab_active_fg : th->tab_inactive_fg;
    float lx = x + 8.0f;
    float text_h = (float)a->ui_h;
    bool attention = tab->bell || tab->activity;
    int bscale = tabh >= 20 ? 2 : 1;
    float bpx = 8.0f * (float)bscale;
    float bell_reserve = attention ? bpx + 6.0f : 0.0f;
    draw_text(a, &a->scene, lx, ty, idx, tc, active);
    float title_x = lx + (float)cmd_width(a, idx, (int)strlen(idx));
    float avail = (x + tabw - 8.0f - bell_reserve) - title_x;
    float clip_x = fmaxf(title_x, vx);
    float clip_r = fminf(title_x + avail, vx + vw);
    if (avail > 0.0f && clip_r > clip_x) {
      int llen = (int)strlen(tab->title);
      float lw = (float)cmd_width(a, tab->title, llen);
      dtm_scene_clip(&a->scene, (DtmRect){clip_x, ty, clip_r - clip_x, text_h});
      if (lw <= avail || !cfg->tab_marquee || llen == 0) {
        draw_text(a, &a->scene, title_x, ty, tab->title, tc, active);
      } else {
        const float gap = 32.0f;
        double total = (double)lw + (double)gap;
        double off = floor(fmod(a->marquee_pos + (double)tab->id * 31.0,
                                total));
        marquee_any = true;
        draw_text(a, &a->scene, title_x - (float)off, ty, tab->title, tc,
                  active);
        draw_text(a, &a->scene, title_x - (float)off + (float)total, ty,
                  tab->title, tc, active);
      }
      dtm_scene_clip(&a->scene, (DtmRect){vx, 0.0f, vw, (float)tabh});
    }
    if (attention) {
      static const char *const bell[8] = {
          "...11...", "..1111..", "..1111..", ".111111.",
          ".111111.", ".111111.", "..1111..", "...11...",
      };
      double t = dtm_now_sec() - a->start_time;
      float pulse =
          0.6f + 0.4f * (0.5f + 0.5f * sinf((float)(t * 6.0 + tab->id)));
      float alpha = (tab->bell ? 0.9f : 0.55f) * pulse;
      DtmColor bc = dtm_color_alpha(th->status_accent, alpha);
      float bx = x + tabw - 8.0f - bpx;
      float by = (float)tabh * 0.5f - bpx * 0.5f;
      for (int r = 0; r < 8; r++) {
        for (int c = 0; c < 8; c++) {
          if (bell[r][c] != '1')
            continue;
          dtm_scene_rect(&a->scene,
                        (DtmRect){bx + (float)(c * bscale),
                                 by + (float)(r * bscale), (float)bscale,
                                 (float)bscale},
                        bc);
        }
      }
    }
    x += tabw + 4.0f;
  }

  dtm_scene_clip(&a->scene,
                (DtmRect){0.0f, 0.0f, (float)a->win_w, (float)a->win_h});
  dtm_scene_rect(&a->scene,
                (DtmRect){0.0f, (float)tabh - 1.0f, (float)a->win_w, 1.0f},
                th->tab_border);

  if (marquee_any != a->marquee_active) {
    a->marquee_active = marquee_any;
    if (marquee_any) {
      a->marquee_hold = 1.0;
      a->marquee_pos = 0.0;
    }
  }
}

void draw_drag_overlays(App *a) {
  if (a->drag_mode == DRAG_PANE && a->drag_pane && a->drag_pane->pane) {
    DtmPane *src = a->drag_pane->pane;
    dtm_scene_rect(&a->scene, src->rect, DTM_RGBA(0, 0, 0, 100));

    if (a->drop_target) {
      DtmRect q = dtm_layout_quadrant_rect(a->drop_target, a->drop_quad);
      DtmColor accent = a->cfg->border_active;
      dtm_scene_rect(&a->scene, q, dtm_color_alpha(accent, 0.22f));
      float bw = 2.0f;
      dtm_scene_rect(&a->scene, (DtmRect){q.x, q.y, q.w, bw}, accent);
      dtm_scene_rect(&a->scene, (DtmRect){q.x, q.y + q.h - bw, q.w, bw}, accent);
      dtm_scene_rect(&a->scene, (DtmRect){q.x, q.y, bw, q.h}, accent);
      dtm_scene_rect(&a->scene, (DtmRect){q.x + q.w - bw, q.y, bw, q.h}, accent);
    }

    const char *label = "MOVE";
    float w = (float)cmd_width(a, label, (int)strlen(label)) + 14.0f;
    float h = (float)a->ui_h + 6.0f;
    float x = (float)a->mouse_x + 14.0f;
    float y = (float)a->mouse_y + 14.0f;
    if (x + w > (float)a->win_w)
      x = (float)a->win_w - w;
    if (y + h > (float)a->win_h)
      y = (float)a->win_h - h;
    if (x < 0.0f)
      x = 0.0f;
    if (y < 0.0f)
      y = 0.0f;
    dtm_scene_rect(&a->scene, (DtmRect){x, y, w, h},
                  dtm_color_alpha(a->cfg->border_active, 0.9f));
    draw_text(a, &a->scene, x + 7.0f, y + 3.0f, label, a->cfg->bg, true);
  } else if (a->drag_mode == DRAG_DIVIDER && a->drag_split) {
    DtmPane *p = a->drag_split;
    DtmColor col = a->cfg->border_active;
    if (p->axis == DTM_SPLIT_X) {
      float cx = (p->a->rect.x + p->a->rect.w + p->b->rect.x) * 0.5f;
      dtm_scene_rect(&a->scene, (DtmRect){cx - 1.0f, p->rect.y, 2.0f, p->rect.h},
                    col);
    } else {
      float cy = (p->a->rect.y + p->a->rect.h + p->b->rect.y) * 0.5f;
      dtm_scene_rect(&a->scene, (DtmRect){p->rect.x, cy - 1.0f, p->rect.w, 2.0f},
                    col);
    }
  }
}

void draw_view_name(App *a, PaneRt *rt, bool active) {
  if (!a->cfg->show_view_names || !rt || !rt->pane || !rt->pane->visible)
    return;
  if (app_view_name_h(a) <= 0)
    return;
  DtmPane *p = rt->pane;
  DtmConfig *cfg = a->cfg;
  DtmTheme *th = &cfg->theme;
  float bw = (float)cfg->border_width;
  float line_y = p->rect.y + bw * 0.5f;
  float x0 = p->rect.x + bw;
  float w = p->rect.w - bw * 2.0f;
  if (w < 20.0f)
    return;

  const char *name = view_display_name(rt);
  float tw = (float)cmd_width(a, name, (int)strlen(name));
  float maxw = w - 8.0f;
  bool fits = tw <= maxw;
  float chip_w = fits ? tw + 12.0f : w;
  float chip_x = x0;
  if (fits) {
    if (cfg->view_name_align == DTM_ALIGN_LEFT)
      chip_x = x0 + 4.0f;
    else if (cfg->view_name_align == DTM_ALIGN_RIGHT)
      chip_x = x0 + w - chip_w - 4.0f;
    else
      chip_x = x0 + (w - chip_w) * 0.5f;
  }
  float ty = line_y - (float)a->ui_h * 0.5f;
  DtmColor col = active ? th->tab_active_fg : th->tab_inactive_fg;

  dtm_scene_rect(&a->scene,
                (DtmRect){chip_x, ty - 1.0f, chip_w, (float)a->ui_h + 2.0f},
                th->bg);
  dtm_scene_clip(&a->scene, (DtmRect){chip_x, line_y - (float)a->ui_h * 0.5f,
                                    chip_w, (float)a->ui_h});
  if (fits)
    draw_text(a, &a->scene, chip_x + 6.0f, ty, name, col, active);
  else
    draw_text(a, &a->scene, x0 + 4.0f, ty, name, col, active);
  dtm_scene_clip(&a->scene,
                (DtmRect){0.0f, 0.0f, (float)a->win_w, (float)a->win_h});
}

void app_build_scene(App *a) {
  DtmConfig *cfg = a->cfg;
  dtm_scene_reset(&a->scene, a->win_w, a->win_h, cfg->bg);

  draw_tab_bar(a);

  DtmTab *tab = dtm_layout_active(&a->layout);
  if (tab && tab->root) {
    int total = count_leaf_panes(tab->root);
    DtmPane **leaves =
        malloc(total ? (size_t)total * sizeof *leaves : sizeof *leaves);
    DtmPane **stack =
        malloc(total ? (size_t)total * sizeof *stack : sizeof *stack);
    int n = 0;
    int sp = 0;
    if (leaves && stack) {
      stack[sp++] = tab->root;
      while (sp > 0 && n < total) {
        DtmPane *p = stack[--sp];
        if (p->leaf) {
          if (p->visible)
            leaves[n++] = p;
        } else {
          if (p->b)
            stack[sp++] = p->b;
          if (p->a)
            stack[sp++] = p->a;
        }
      }
    }

    for (int i = 0; i < n; i++) {
      PaneRt *rt = leaves[i]->data;
      if (rt)
        draw_border(a, rt, leaves[i] == tab->active);
    }
    for (int i = 0; i < n; i++) {
      PaneRt *rt = leaves[i]->data;
      if (rt && rt->view && rt->view->vt->render)
        rt->view->vt->render(rt->view, &a->scene, a->cfg,
                             leaves[i] == tab->active);
    }
    for (int i = 0; i < n; i++) {
      PaneRt *rt = leaves[i]->data;
      if (rt)
        draw_view_name(a, rt, leaves[i] == tab->active);
    }
    for (int i = 0; i < n; i++) {
      PaneRt *rt = leaves[i]->data;
      if (rt && leaves[i] == tab->active)
        draw_cursor(a, rt);
    }
    free(leaves);
    free(stack);
  }

  draw_drag_overlays(a);
  if (a->palette_active)
    draw_palette(a);
  draw_status_bar(a);
}

void draw_status_bar(App *a) {
  DtmConfig *cfg = a->cfg;
  int h = app_status_bar_h(a);
  if (h <= 0)
    return;
  DtmTheme *th = &cfg->theme;
  float y = (float)a->win_h - (float)h;
  dtm_scene_rect(&a->scene, (DtmRect){0.0f, y, (float)a->win_w, (float)h},
                th->status_bg);
  dtm_scene_rect(&a->scene, (DtmRect){0.0f, y, (float)a->win_w, 1.0f},
                th->status_border);

  float cy = y + ((float)h - (float)a->ui_h) * 0.5f;
  if (cy < y)
    cy = y;
  char mode[32];
  snprintf(mode, sizeof mode, "%s", dtm_mode_name(a->mode));
  for (char *p = mode; *p; p++)
    *p = (char)toupper((unsigned char)*p);
  float chip_w = (float)cmd_width(a, mode, (int)strlen(mode)) + 14.0f;
  dtm_scene_rect(&a->scene, (DtmRect){8.0f, y + 3.0f, chip_w, (float)h - 6.0f},
                th->status_accent);
  draw_text(a, &a->scene, 15.0f, cy, mode, th->status_bg, true);

  DtmTab *tab = dtm_layout_active(&a->layout);
  int ntabs = a->layout.ntabs;
  int tabno = tab ? dtm_layout_tab_index(&a->layout, tab) + 1 : 0;
  int panes = tab ? count_leaf_panes(tab->root) : 0;
  int pno = tab ? active_pane_number(tab) : 0;
  char info[256];
  snprintf(info, sizeof info, "%s   Tab %d/%d   Pane %d/%d",
           a->dark_theme ? "DARK" : "LIGHT", tabno, ntabs, pno, panes);
  float x = 8.0f + chip_w + 12.0f;
  draw_text(a, &a->scene, x, cy, info, th->status_fg, false);
  x += (float)cmd_width(a, info, (int)strlen(info)) + 14.0f;

  float right_reserve = 88.0f;
  char clock[16] = {0};
  time_t now = time(NULL);
  struct tm tmv;
  if (localtime_r(&now, &tmv))
    strftime(clock, sizeof clock, "%H:%M:%S", &tmv);
  float clock_w = (float)cmd_width(a, clock, (int)strlen(clock));
  float clock_x = (float)a->win_w - 8.0f - right_reserve - clock_w - 12.0f;
  draw_text(a, &a->scene, clock_x, cy, clock, th->status_fg, false);

  const char *msg = a->status_msg[0] ? a->status_msg : "Ctrl+Shift+P: commands";
  DtmColor mcol =
      a->status_msg[0] ? th->status_fg : dtm_color_alpha(th->status_fg, 0.65f);
  float msg_w = clock_x - x - 8.0f;
  if (msg_w > 40.0f) {
    dtm_scene_clip(&a->scene, (DtmRect){x, cy, msg_w, (float)a->ui_h});
    draw_text(a, &a->scene, x, cy, msg, mcol, false);
    dtm_scene_clip(&a->scene,
                  (DtmRect){0.0f, 0.0f, (float)a->win_w, (float)a->win_h});
  }

  if (!cfg->status_animation)
    return;

  static const char *const frame0[8] = {
      "00100100", "00011000", "00111100", "01111110",
      "11111111", "11011011", "11111111", "00100100",
  };
  static const char *const frame1[8] = {
      "00100100", "10011001", "10111101", "11111111",
      "11111111", "11011011", "00100100", "01000010",
  };
  int scale = h >= 22 ? 2 : 1;
  int sprite = 8 * scale;
  float area = right_reserve - 8.0f;
  int range = (int)area - sprite;
  if (range < 1)
    range = 1;
  double t = dtm_now_sec() - a->start_time;
  int step = (int)(t * 14.0) % (range * 2);
  int off = step < range ? step : range * 2 - step;
  int bob = ((int)(t * 4.0)) & 1;
  const char *const *frame = ((int)(t * 7.0)) & 1 ? frame1 : frame0;
  float sx = (float)a->win_w - 8.0f - area + (float)off;
  float sy = y + (float)(h - sprite) * 0.5f + (float)bob;
  for (int r = 0; r < 8; r++) {
    for (int c = 0; c < 8; c++) {
      if (frame[r][c] != '1')
        continue;
      dtm_scene_rect(&a->scene,
                    (DtmRect){sx + (float)(c * scale), sy + (float)(r * scale),
                             (float)scale, (float)scale},
                    th->status_accent);
    }
  }
}

void draw_text_hl(App *a, DtmScene *scene, float x, float y,
                         const char *text, DtmColor base, DtmColor hl,
                         const int *pos, int npos) {
  int len = (int)strlen(text);
  int off = 0;
  int pi = 0;
  while (off < len) {
    uint32_t cp;
    int adv = dtm_utf8_decode(text + off, len - off, &cp);
    if (adv <= 0)
      break;
    bool hit = false;
    while (pi < npos && pos[pi] < off)
      pi++;
    if (pi < npos && pos[pi] == off)
      hit = true;
    int w = ui_advance(a, cp, false);
    dtm_scene_glyph(scene, (DtmRect){x, y, (float)w, (float)a->ui_h}, cp,
                   hit ? hl : base, false, false, 0.0f, a->ui_font);
    x += (float)w;
    off += adv;
  }
}

int cmd_width(App *a, const char *s, int n) {
  int px = 0;
  int i = 0;
  while (i < n) {
    uint32_t cp;
    int adv = dtm_utf8_decode(s + i, n - i, &cp);
    if (adv <= 0)
      break;
    i += adv;
    px += ui_advance(a, cp, false);
  }
  return px;
}

