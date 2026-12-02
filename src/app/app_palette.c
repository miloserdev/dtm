#include "app_internal.h"





















int palette_match(const char *text, const char *query, int *pos,
                         int maxpos, int *npos) {
  if (npos)
    *npos = 0;
  if (!query || !*query)
    return 0;
  int score = 0;
  int ti = 0;
  int last = -2;
  int n = 0;
  for (int qi = 0; query[qi]; qi++) {
    unsigned char qc = (unsigned char)tolower((unsigned char)query[qi]);
    while (text[ti] && (unsigned char)tolower((unsigned char)text[ti]) != qc)
      ti++;
    if (!text[ti])
      return -1;
    if (pos && n < maxpos)
      pos[n++] = ti;
    score += 10;
    if (ti == last + 1)
      score += 18;
    if (ti == 0 || text[ti - 1] == ' ' || text[ti - 1] == ':')
      score += 25;
    last = ti;
    ti++;
  }
  if (npos)
    *npos = n;
  return score;
}

bool palette_is_last(const DtmPaletteItem *it, const char *last) {
  if (!last || !*last || !it || !it->command)
    return false;
  size_t n = strlen(it->command);
  if (strncmp(last, it->command, n) != 0)
    return false;
  if (it->needs_arg)
    return true;
  return last[n] == '\0';
}

void palette_refilter(App *a) {
  int nitems = 0;
  const DtmPaletteItem *items = a->pal_menu
                                   ? dtm_commands_submenu(a->pal_menu, &nitems)
                                   : dtm_commands_palette(&nitems);
  int count = 0;
  int scores[64];
  for (int i = 0; i < nitems && count < 64; i++) {
    char text[220];
    if (items[i].category && items[i].category[0])
      snprintf(text, sizeof text, "%s: %s", items[i].category, items[i].label);
    else
      snprintf(text, sizeof text, "%s", items[i].label);
    int sc = palette_match(text, a->cmd_line, NULL, 0, NULL);
    if (sc < 0)
      continue;
    int j = count;
    while (j > 0 && scores[j - 1] < sc) {
      scores[j] = scores[j - 1];
      a->pal_items[j] = a->pal_items[j - 1];
      j--;
    }
    scores[j] = sc;
    a->pal_items[j] = &items[i];
    count++;
  }
  for (int i = 1; i < count && !a->pal_menu; i++) {
    if (palette_is_last(a->pal_items[i], a->last_command)) {
      const DtmPaletteItem *it = a->pal_items[i];
      int sc = scores[i];
      for (int j = i; j > 0; j--) {
        a->pal_items[j] = a->pal_items[j - 1];
        scores[j] = scores[j - 1];
      }
      a->pal_items[0] = it;
      scores[0] = sc;
      break;
    }
  }
  a->pal_count = count;
  a->pal_sel = 0;
  a->dirty = true;
}

void fmt_key_hint(const char *key, char *out, size_t cap) {
  if (!key || !*key) {
    out[0] = '\0';
    return;
  }
  size_t o = 0;
  const char *s = key;
  while (*s && o + 1 < cap) {
    const char *e = strchr(s, '+');
    size_t n = e ? (size_t)(e - s) : strlen(s);
    char tok[32];
    if (n >= sizeof tok)
      n = sizeof tok - 1;
    memcpy(tok, s, n);
    tok[n] = '\0';
    const char *mapped = NULL;
    if (strcasecmp(tok, "ctrl") == 0)
      mapped = "Ctrl";
    else if (strcasecmp(tok, "shift") == 0)
      mapped = "Shift";
    else if (strcasecmp(tok, "alt") == 0)
      mapped = "Alt";
    else if (strcasecmp(tok, "super") == 0)
      mapped = "Super";
    else if (strcasecmp(tok, "pageup") == 0)
      mapped = "PageUp";
    else if (strcasecmp(tok, "pagedown") == 0)
      mapped = "PageDown";
    else if (strcasecmp(tok, "escape") == 0)
      mapped = "Esc";
    else if (strcasecmp(tok, "space") == 0)
      mapped = "Space";
    else if (strcasecmp(tok, "return") == 0 || strcasecmp(tok, "enter") == 0)
      mapped = "Enter";
    if (o > 0 && o + 1 < cap)
      out[o++] = '+';
    if (mapped) {
      size_t m = strlen(mapped);
      if (o + m >= cap)
        m = cap - o - 1;
      memcpy(out + o, mapped, m);
      o += m;
    } else {
      for (size_t i = 0; tok[i] && o + 1 < cap; i++) {
        char c = tok[i];
        if (i == 0)
          c = (char)toupper((unsigned char)c);
        out[o++] = c;
      }
    }
    if (!e)
      break;
    s = e + 1;
  }
  out[o] = '\0';
}

void pal_host_apply(void *user, const char *action) {
  app_action_text(user, action);
}

void pal_host_output(void *user, const char *text) {
  App *a = user;
  size_t len = strlen(a->pal_text);
  if (len > 0 && a->pal_text[len - 1] != '\n' && len + 1 < sizeof a->pal_text)
    a->pal_text[len++] = '\n';
  if (len < sizeof a->pal_text - 1)
    snprintf(a->pal_text + len, sizeof a->pal_text - len, "%s", text);
}

int pal_text_lines(App *a) {
  if (!a->pal_text[0])
    return 0;
  int n = 1;
  for (const char *p = a->pal_text; *p; p++)
    if (*p == '\n')
      n++;
  return n;
}

void app_palette_close(App *a) {
  a->palette_active = false;
  a->cmd_active = false;
  a->pal_mode = PAL_COMMANDS;
  a->cmd_line[0] = '\0';
  a->cmd_len = 0;
  a->cmd_pos = 0;
  a->pal_menu = NULL;
  a->pal_menu_title[0] = '\0';
  a->pal_menu_query[0] = '\0';
  a->swallow_text = true;
  a->dirty = true;
}

void app_palette_enter(App *a, const DtmPaletteItem *item) {
  if (!item || !item->submenu || !*item->submenu)
    return;
  snprintf(a->pal_menu_query, sizeof a->pal_menu_query, "%s", a->cmd_line);
  a->pal_menu = item->submenu;
  snprintf(a->pal_menu_title, sizeof a->pal_menu_title, "%s: %s",
           item->category ? item->category : "",
           item->label ? item->label : "menu");
  a->cmd_line[0] = '\0';
  a->cmd_len = 0;
  a->cmd_pos = 0;
  a->pal_sel = 0;
  palette_refilter(a);
  a->swallow_text = true;
  a->dirty = true;
}

void app_palette_back(App *a) {
  if (a->pal_mode == PAL_COMMANDS) {
    if (a->pal_menu) {
      a->pal_menu = NULL;
      a->pal_menu_title[0] = '\0';
      snprintf(a->cmd_line, sizeof a->cmd_line, "%s", a->pal_menu_query);
      a->cmd_len = (int)strlen(a->cmd_line);
      a->cmd_pos = a->cmd_len;
      palette_refilter(a);
      a->swallow_text = true;
      a->dirty = true;
      return;
    }
    app_palette_close(a);
    return;
  }
  a->pal_mode = PAL_COMMANDS;
  snprintf(a->cmd_line, sizeof a->cmd_line, "%s", a->pal_saved_query);
  a->cmd_len = (int)strlen(a->cmd_line);
  a->cmd_pos = a->cmd_len;
  palette_refilter(a);
  a->swallow_text = true;
  a->dirty = true;
}

void app_palette_execute_line(App *a, const char *line,
                                     const char *label, const char *title) {
  if (!line || !*line)
    return;
  if (a->pal_mode == PAL_COMMANDS)
    snprintf(a->pal_saved_query, sizeof a->pal_saved_query, "%s", a->cmd_line);
  a->pal_text[0] = '\0';

  DtmCommandHost host = {
      .user = a,
      .apply = pal_host_apply,
      .output = pal_host_output,
  };
  int rc = dtm_commands_execute(&host, line);
  snprintf(a->last_command, sizeof a->last_command, "%s", line);

  if (a->pal_text[0]) {
    a->pal_mode = PAL_TEXT;
    const char *t = title;
    if (!t)
      t = strncmp(line, "help", 4) == 0 ? "Help" : "Output";
    snprintf(a->pal_title, sizeof a->pal_title, "%s", t);
    a->pal_text_scroll = 0;
    a->cmd_line[0] = '\0';
    a->cmd_len = 0;
    a->cmd_pos = 0;
  } else if (rc == 0) {
    snprintf(a->status_msg, sizeof a->status_msg, "ok: %s",
             (label && *label) ? label : line);
    app_palette_close(a);
  } else {
    snprintf(a->pal_text, sizeof a->pal_text, "error: command failed");
    snprintf(a->pal_title, sizeof a->pal_title, "Error");
    a->pal_mode = PAL_TEXT;
    a->pal_text_scroll = 0;
    a->cmd_line[0] = '\0';
    a->cmd_len = 0;
    a->cmd_pos = 0;
  }
  a->swallow_text = true;
  a->dirty = true;
}

void draw_palette(App *a) {
  DtmConfig *cfg = a->cfg;
  DtmTheme *th = &cfg->theme;
  float pad = (float)cfg->padding;
  float pw = fminf(760.0f, (float)a->win_w - pad * 2.0f - 40.0f);
  if (pw < 320.0f)
    pw = (float)a->win_w - pad * 2.0f;
  if (pw < 120.0f)
    pw = 120.0f;
  float px = ((float)a->win_w - pw) * 0.5f;

  bool cmd_mode = a->pal_mode == PAL_COMMANDS;
  bool text_mode = a->pal_mode == PAL_TEXT;
  int body_total = 0;
  int body_visible = 1;
  int body_first = 0;
  float detail_h = 0.0f;

  if (cmd_mode) {
    body_total = a->pal_count;
    body_visible = a->pal_count < 9 ? a->pal_count : 9;
    if (body_visible < 1)
      body_visible = 1;
    body_first =
        a->pal_sel > body_visible / 2 ? a->pal_sel - body_visible / 2 : 0;
    if (body_first + body_visible > a->pal_count)
      body_first =
          a->pal_count > body_visible ? a->pal_count - body_visible : 0;
    if (body_first < 0)
      body_first = 0;
    detail_h = (float)a->ui_h + 2.0f;
  } else if (text_mode) {
    body_total = pal_text_lines(a);
    body_visible = body_total < 12 ? body_total : 12;
    if (body_visible < 1)
      body_visible = 1;
    int maxscroll = body_total > body_visible ? body_total - body_visible : 0;
    body_first = dtm_clampi(a->pal_text_scroll, 0, maxscroll);
  } else {
    body_visible = 2;
  }

  float input_h = (float)a->ui_h + 16.0f;
  float row_h = (float)a->ui_h + 4.0f;
  float footer_h = (float)a->ui_h + 4.0f;
  float panel_h = 8.0f + input_h + 6.0f + (float)body_visible * row_h + 4.0f +
                  detail_h + footer_h + 6.0f;
  float py = 24.0f + (float)app_tab_bar_h(a);
  if (py + panel_h > (float)a->win_h - pad) {
    py = (float)a->win_h - pad - panel_h;
    if (py < pad)
      py = pad;
  }

  DtmColor bg = th->quick_bg;
  DtmColor border = th->quick_border;
  DtmColor input_bg = th->quick_input_bg;
  DtmColor fg = th->quick_fg;
  DtmColor muted = th->quick_muted;
  DtmColor sel = th->quick_sel_bg;
  DtmColor accent = th->quick_input_border;
  DtmColor match = th->quick_match;

  dtm_scene_rect(&a->scene, (DtmRect){px + 6.0f, py + 8.0f, pw, panel_h},
                th->shadow);
  dtm_scene_rect(&a->scene, (DtmRect){px, py, pw, panel_h}, bg);
  dtm_scene_rect(&a->scene, (DtmRect){px, py, pw, 1.0f}, border);
  dtm_scene_rect(&a->scene, (DtmRect){px, py + panel_h - 1.0f, pw, 1.0f}, border);
  dtm_scene_rect(&a->scene, (DtmRect){px, py, 1.0f, panel_h}, border);
  dtm_scene_rect(&a->scene, (DtmRect){px + pw - 1.0f, py, 1.0f, panel_h}, border);

  float ix = px + 8.0f;
  float iy = py + 8.0f;
  float iw = pw - 16.0f;
  dtm_scene_rect(&a->scene, (DtmRect){ix, iy, iw, input_h}, input_bg);
  dtm_scene_rect(&a->scene, (DtmRect){ix, iy, iw, 1.0f}, accent);
  dtm_scene_rect(&a->scene, (DtmRect){ix, iy + input_h - 1.0f, iw, 1.0f}, accent);
  dtm_scene_rect(&a->scene, (DtmRect){ix, iy, 1.0f, input_h}, accent);
  dtm_scene_rect(&a->scene, (DtmRect){ix + iw - 1.0f, iy, 1.0f, input_h}, accent);

  float icon_y = iy + (input_h - (float)a->ui_h) * 0.5f;
  float text_x = ix + 16.0f;
  float text_w = iw - 28.0f;

  if (text_mode) {
    draw_text(a, &a->scene, text_x, icon_y, a->pal_title, th->quick_input_fg,
              true);
  } else {
    draw_text(a, &a->scene, ix + 12.0f, icon_y, "\uF002", muted, false);
    text_x = ix + 38.0f;
    text_w = iw - 50.0f;
    int start = 0;
    while (start < a->cmd_pos &&
           (float)cmd_width(a, a->cmd_line + start, a->cmd_pos - start) >
               text_w - (float)a->ui_w)
      start = cmd_next_boundary(a->cmd_line, start, a->cmd_len);
    if (a->cmd_len == 0) {
      const char *placeholder = a->pal_mode == PAL_ARGS ? "Type arguments"
                                : a->pal_menu
                                    ? a->pal_menu_title
                                    : "Type the name of a command to run";
      draw_text(a, &a->scene, text_x, icon_y, placeholder, muted, false);
    } else {
      dtm_scene_clip(&a->scene,
                    (DtmRect){text_x, icon_y, text_w, (float)a->ui_h});
      draw_text(a, &a->scene, text_x, icon_y, a->cmd_line + start,
                th->quick_input_fg, false);
      dtm_scene_clip(&a->scene,
                    (DtmRect){0.0f, 0.0f, (float)a->win_w, (float)a->win_h});
    }
    float cx =
        text_x + (float)cmd_width(a, a->cmd_line + start, a->cmd_pos - start);
    if (cx > text_x + text_w)
      cx = text_x + text_w;
    float alpha =
        0.55f +
        0.45f * (0.5f + 0.5f * cosf((float)(a->blink_phase * 2.0 * M_PI)));
    dtm_scene_rect(&a->scene, (DtmRect){cx, icon_y, 2.0f, (float)a->ui_h},
                  dtm_color_alpha(accent, alpha));
  }

  float list_y = iy + input_h + 6.0f;
  dtm_scene_rect(&a->scene, (DtmRect){px, list_y - 3.0f, pw, 1.0f}, border);

  dtm_scene_clip(&a->scene, (DtmRect){px + 6.0f, list_y, pw - 12.0f,
                                    (float)body_visible * row_h});

  if (cmd_mode) {
    for (int row = 0; row < body_visible; row++) {
      int idx = body_first + row;
      if (idx >= a->pal_count)
        break;
      const DtmPaletteItem *it = a->pal_items[idx];
      float ry = list_y + (float)row * row_h;
      bool selected = idx == a->pal_sel;
      if (selected)
        dtm_scene_rect(&a->scene, (DtmRect){px + 8.0f, ry, pw - 16.0f, row_h},
                      sel);

      char label[220];
      if (it->category && it->category[0])
        snprintf(label, sizeof label, "%s: %s", it->category, it->label);
      else
        snprintf(label, sizeof label, "%s", it->label);

      int pos[64];
      int npos = 0;
      palette_match(label, a->cmd_line, pos, 64, &npos);
      float ty = ry + (row_h - (float)a->ui_h) * 0.5f;
      DtmColor row_fg = selected ? th->quick_sel_fg : fg;
      DtmColor row_hl = selected ? th->quick_match_sel : match;
      draw_text_hl(a, &a->scene, px + 16.0f, ty, label, row_fg, row_hl, pos,
                   npos);

      if (it->action && *it->action) {
        const char *key =
            dtm_keys_key_for_action(&a->keys, DTM_MODE_NORMAL, it->action);
        if (key) {
          char hint[96];
          fmt_key_hint(key, hint, sizeof hint);
          float hw = (float)cmd_width(a, hint, (int)strlen(hint));
          draw_text(a, &a->scene, px + pw - 16.0f - hw, ty, hint,
                    selected ? th->quick_sel_fg : muted, false);
        }
      }
    }
    if (a->pal_count == 0)
      draw_text(a, &a->scene, px + 16.0f, list_y + 2.0f, "No matching commands",
                muted, false);
  } else if (a->pal_mode == PAL_ARGS) {
    float ty = list_y + 2.0f;
    draw_text(a, &a->scene, px + 16.0f, ty, a->pal_ctx_label, accent, true);
    if (a->pal_ctx_desc[0])
      draw_text(a, &a->scene, px + 16.0f, ty + row_h, a->pal_ctx_desc, muted,
                false);
  } else {
    int line_no = 0;
    const char *p = a->pal_text;
    int drawn = 0;
    while (*p && line_no < body_first + body_visible) {
      const char *e = strchr(p, '\n');
      size_t n = e ? (size_t)(e - p) : strlen(p);
      if (line_no >= body_first) {
        char line[512];
        if (n >= sizeof line)
          n = sizeof line - 1;
        memcpy(line, p, n);
        line[n] = '\0';
        while (n > 0 && line[n - 1] == '\r')
          line[--n] = '\0';
        float ty = list_y + (float)drawn * row_h;
        draw_text(a, &a->scene, px + 16.0f, ty, line, fg, false);
        drawn++;
      }
      line_no++;
      if (!e)
        break;
      p = e + 1;
    }
    if (body_total == 0)
      draw_text(a, &a->scene, px + 16.0f, list_y + 2.0f, "(empty)", muted,
                false);
  }
  dtm_scene_clip(&a->scene,
                (DtmRect){0.0f, 0.0f, (float)a->win_w, (float)a->win_h});

  float list_h = (float)body_visible * row_h;
  if (cmd_mode && a->pal_count > body_visible) {
    float track_y = list_y;
    dtm_scene_rect(&a->scene, (DtmRect){px + pw - 8.0f, track_y, 3.0f, list_h},
                  dtm_color_alpha(muted, 0.25f));
    float thumb_h = list_h * (float)body_visible / (float)a->pal_count;
    if (thumb_h < 12.0f)
      thumb_h = 12.0f;
    float thumb_y = track_y + (list_h - thumb_h) * (float)body_first /
                                  (float)(a->pal_count - body_visible);
    dtm_scene_rect(&a->scene, (DtmRect){px + pw - 8.0f, thumb_y, 3.0f, thumb_h},
                  dtm_color_alpha(muted, 0.65f));
  } else if (text_mode && body_total > body_visible) {
    dtm_scene_rect(&a->scene, (DtmRect){px + pw - 8.0f, list_y, 3.0f, list_h},
                  dtm_color_alpha(muted, 0.25f));
    float thumb_h = list_h * (float)body_visible / (float)body_total;
    if (thumb_h < 12.0f)
      thumb_h = 12.0f;
    float thumb_y = list_y + (list_h - thumb_h) * (float)body_first /
                                 (float)(body_total - body_visible);
    dtm_scene_rect(&a->scene, (DtmRect){px + pw - 8.0f, thumb_y, 3.0f, thumb_h},
                  dtm_color_alpha(muted, 0.65f));
  }

  float fy = list_y + list_h + 4.0f;
  if (cmd_mode) {
    float dy = fy;
    if (a->pal_count > 0) {
      const DtmPaletteItem *it = a->pal_items[a->pal_sel];
      dtm_scene_clip(&a->scene, (DtmRect){px + 10.0f, dy, pw - 20.0f, detail_h});
      draw_text(a, &a->scene, px + 16.0f, dy + 1.0f,
                it->description ? it->description : "", muted, false);
      dtm_scene_clip(&a->scene,
                    (DtmRect){0.0f, 0.0f, (float)a->win_w, (float)a->win_h});
    }
    fy += detail_h;
  }

  char left[192];
  if (cmd_mode)
    snprintf(left, sizeof left, "%d command%s", a->pal_count,
             a->pal_count == 1 ? "" : "s");
  else
    snprintf(left, sizeof left, "%s", a->pal_title);

  draw_text(a, &a->scene, px + 16.0f, fy, left, muted, false);
  const char *hint;
  if (cmd_mode)
    hint = a->pal_menu ? "Enter: open   Up/Down: navigate   Esc: back"
           : a->pal_count == 0 && a->cmd_len > 0
               ? "Enter: run typed line   Esc: close"
               : "Enter: run   Up/Down: navigate   Esc: close";
  else if (a->pal_mode == PAL_ARGS)
    hint = "Enter: run   Esc: back";
  else
    hint = "Up/Down: scroll   Esc: back";
  float hw = (float)cmd_width(a, hint, (int)strlen(hint));
  float lw = (float)cmd_width(a, left, (int)strlen(left));
  if (px + pw - 16.0f - hw > px + 16.0f + lw + 16.0f)
    draw_text(a, &a->scene, px + pw - 16.0f - hw, fy, hint, muted, false);
}

void app_palette_run(App *a) {
  if (a->pal_mode != PAL_COMMANDS)
    return;
  if (a->pal_count > 0) {
    const DtmPaletteItem *it = a->pal_items[a->pal_sel];
    if (it->submenu && *it->submenu) {
      app_palette_enter(a, it);
      return;
    }
    if (it->needs_arg) {
      snprintf(a->pal_saved_query, sizeof a->pal_saved_query, "%s",
               a->cmd_line);
      a->pal_mode = PAL_ARGS;
      snprintf(a->cmd_line, sizeof a->cmd_line, "%s", it->command);
      a->cmd_len = (int)strlen(a->cmd_line);
      a->cmd_pos = a->cmd_len;
      snprintf(a->pal_ctx_label, sizeof a->pal_ctx_label, "%s: %s",
               it->category, it->label);
      snprintf(a->pal_ctx_desc, sizeof a->pal_ctx_desc, "%s",
               it->description ? it->description : "");
      a->swallow_text = true;
      a->dirty = true;
      return;
    }
    char label[192];
    snprintf(label, sizeof label, "%s: %s", it->category, it->label);
    snprintf(a->cmd_line, sizeof a->cmd_line, "%s", it->command);
    a->cmd_len = (int)strlen(a->cmd_line);
    a->cmd_pos = a->cmd_len;
    app_palette_execute_line(a, it->command, label,
                             strcmp(it->command, "help") == 0 ? "Help" : NULL);
    return;
  }
  if (a->cmd_len > 0)
    app_palette_execute_line(a, a->cmd_line, a->cmd_line, NULL);
  else
    app_palette_close(a);
}

void app_palette_open(App *a) {
  if (a->drag_mode != DRAG_NONE)
    drag_reset(a);
  a->cmd_active = true;
  a->palette_active = true;
  a->pal_mode = PAL_COMMANDS;
  a->cmd_line[0] = '\0';
  a->cmd_len = 0;
  a->cmd_pos = 0;
  a->pal_sel = 0;
  a->pal_text[0] = '\0';
  a->pal_title[0] = '\0';
  a->pal_text_scroll = 0;
  a->pal_ctx_label[0] = '\0';
  a->pal_ctx_desc[0] = '\0';
  a->pal_saved_query[0] = '\0';
  a->pal_menu = NULL;
  a->pal_menu_title[0] = '\0';
  a->pal_menu_query[0] = '\0';
  palette_refilter(a);
  a->swallow_text = true;
  a->dirty = true;
}



