#include "app_internal.h"

int cmd_prev_boundary(const char *s, int pos) {
  if (pos <= 0)
    return 0;
  pos--;
  while (pos > 0 && ((unsigned char)s[pos] & 0xC0) == 0x80)
    pos--;
  return pos;
}

int cmd_next_boundary(const char *s, int pos, int len) {
  if (pos >= len)
    return len;
  pos++;
  while (pos < len && ((unsigned char)s[pos] & 0xC0) == 0x80)
    pos++;
  return pos;
}

void app_cmd_insert_text(App *a, const char *text) {
  if (!a->cmd_active || !text)
    return;
  size_t n = strlen(text);
  if (n == 0 || (size_t)a->cmd_len + n >= sizeof a->cmd_line)
    return;
  memmove(a->cmd_line + a->cmd_pos + n, a->cmd_line + a->cmd_pos,
          (size_t)(a->cmd_len - a->cmd_pos) + 1);
  memcpy(a->cmd_line + a->cmd_pos, text, n);
  a->cmd_len += (int)n;
  a->cmd_pos += (int)n;
  if (a->palette_active && a->pal_mode == PAL_COMMANDS)
    palette_refilter(a);
  a->dirty = true;
}

void app_cmd_delete_range(App *a, int start, int end) {
  if (start < 0)
    start = 0;
  if (end > a->cmd_len)
    end = a->cmd_len;
  if (start >= end)
    return;
  memmove(a->cmd_line + start, a->cmd_line + end,
          (size_t)(a->cmd_len - end) + 1);
  a->cmd_len -= end - start;
  a->cmd_pos = start;
  if (a->palette_active && a->pal_mode == PAL_COMMANDS)
    palette_refilter(a);
  a->dirty = true;
}

void app_cmd_kill_range(App *a, int start, int end) {
  if (start < 0)
    start = 0;
  if (end > a->cmd_len)
    end = a->cmd_len;
  if (start >= end)
    return;
  int n = end - start;
  if (n > (int)sizeof a->cmd_kill - 1)
    n = sizeof a->cmd_kill - 1;
  memcpy(a->cmd_kill, a->cmd_line + start, (size_t)n);
  a->cmd_kill[n] = '\0';
  a->cmd_kill_len = n;
  app_cmd_delete_range(a, start, end);
}

void app_cmd_yank(App *a) {
  if (a->cmd_kill_len > 0)
    app_cmd_insert_text(a, a->cmd_kill);
}

bool cmd_word_char(unsigned char c) { return isalnum(c) || c == '_'; }

int cmd_prev_word_start(App *a) {
  int i = a->cmd_pos;
  while (i > 0 && !cmd_word_char((unsigned char)a->cmd_line[i - 1]))
    i--;
  while (i > 0 && cmd_word_char((unsigned char)a->cmd_line[i - 1]))
    i--;
  return i;
}

int cmd_prev_space_word_start(App *a) {
  int i = a->cmd_pos;
  while (i > 0 && isspace((unsigned char)a->cmd_line[i - 1]))
    i--;
  while (i > 0 && !isspace((unsigned char)a->cmd_line[i - 1]))
    i--;
  return i;
}

int cmd_next_word_end(App *a) {
  int i = a->cmd_pos;
  while (i < a->cmd_len && !cmd_word_char((unsigned char)a->cmd_line[i]))
    i++;
  while (i < a->cmd_len && cmd_word_char((unsigned char)a->cmd_line[i]))
    i++;
  return i;
}

void app_cmd_key(App *a, const DtmInputEvent *ev) {
  uint32_t sym = ev->key;
  uint32_t low = sym;
  if (low >= 'A' && low <= 'Z')
    low += 32;
  bool ctrl = (ev->mods & DTM_MOD_CTRL) != 0;
  bool alt = (ev->mods & DTM_MOD_ALT) != 0;
  bool shift = (ev->mods & DTM_MOD_SHIFT) != 0;
  bool handled = false;

  if (a->pal_mode == PAL_TEXT) {
    int lines = pal_text_lines(a);
    int visible = 12;
    int maxscroll = lines > visible ? lines - visible : 0;
    if (sym == XKB_KEY_Up) {
      if (a->pal_text_scroll > 0)
        a->pal_text_scroll--;
    } else if (sym == XKB_KEY_Down) {
      if (a->pal_text_scroll < maxscroll)
        a->pal_text_scroll++;
    } else if (sym == XKB_KEY_Prior) {
      a->pal_text_scroll =
          dtm_clampi(a->pal_text_scroll - visible, 0, maxscroll);
    } else if (sym == XKB_KEY_Next) {
      a->pal_text_scroll =
          dtm_clampi(a->pal_text_scroll + visible, 0, maxscroll);
    } else if (sym == XKB_KEY_Home) {
      a->pal_text_scroll = 0;
    } else if (sym == XKB_KEY_End) {
      a->pal_text_scroll = maxscroll;
    } else if (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter ||
               sym == XKB_KEY_Escape || (ctrl && (low == 'g' || low == 'c'))) {
      app_palette_back(a);
      return;
    }
    a->swallow_text = true;
    a->dirty = true;
    return;
  }

  if (a->pal_mode == PAL_ARGS) {
    if (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) {
      a->swallow_text = true;
      if (a->cmd_len > 0)
        app_palette_execute_line(a, a->cmd_line, a->pal_ctx_label, NULL);
      return;
    }
    if (sym == XKB_KEY_Escape || (ctrl && (low == 'g' || low == 'c'))) {
      app_palette_back(a);
      return;
    }
    if (sym == XKB_KEY_Tab) {
      a->swallow_text = true;
      return;
    }
  } else {
    int n = a->pal_count;
    if (sym == XKB_KEY_Up || (ctrl && low == 'p') ||
        (sym == XKB_KEY_Tab && shift)) {
      if (n > 0)
        a->pal_sel = (a->pal_sel + n - 1) % n;
      a->swallow_text = true;
      a->dirty = true;
      return;
    }
    if (sym == XKB_KEY_Down || (ctrl && low == 'n') ||
        (sym == XKB_KEY_Tab && !shift)) {
      if (n > 0)
        a->pal_sel = (a->pal_sel + 1) % n;
      a->swallow_text = true;
      a->dirty = true;
      return;
    }
    if (sym == XKB_KEY_Prior) {
      if (n > 0)
        a->pal_sel = dtm_clampi(a->pal_sel - 9, 0, n - 1);
      a->swallow_text = true;
      a->dirty = true;
      return;
    }
    if (sym == XKB_KEY_Next) {
      if (n > 0)
        a->pal_sel = dtm_clampi(a->pal_sel + 9, 0, n - 1);
      a->swallow_text = true;
      a->dirty = true;
      return;
    }
    if (sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) {
      a->swallow_text = true;
      app_palette_run(a);
      return;
    }
    if (sym == XKB_KEY_Escape || (ctrl && (low == 'g' || low == 'c'))) {
      app_palette_back(a);
      return;
    }
  }

  if (sym == XKB_KEY_BackSpace) {
    if ((ctrl || alt) && a->cmd_pos > 0)
      app_cmd_kill_range(a, cmd_prev_space_word_start(a), a->cmd_pos);
    else if (a->cmd_pos > 0)
      app_cmd_delete_range(a, cmd_prev_boundary(a->cmd_line, a->cmd_pos),
                           a->cmd_pos);
    handled = true;
  } else if (sym == XKB_KEY_Delete) {
    int next = cmd_next_boundary(a->cmd_line, a->cmd_pos, a->cmd_len);
    if (ctrl || alt)
      app_cmd_kill_range(a, a->cmd_pos, cmd_next_word_end(a));
    else if (a->cmd_pos < a->cmd_len)
      app_cmd_delete_range(a, a->cmd_pos, next);
    handled = true;
  } else if (sym == XKB_KEY_Left) {
    a->cmd_pos = cmd_prev_boundary(a->cmd_line, a->cmd_pos);
    handled = true;
  } else if (sym == XKB_KEY_Right) {
    a->cmd_pos = cmd_next_boundary(a->cmd_line, a->cmd_pos, a->cmd_len);
    handled = true;
  } else if (sym == XKB_KEY_Home || (ctrl && low == 'a')) {
    a->cmd_pos = 0;
    handled = true;
  } else if (sym == XKB_KEY_End || (ctrl && low == 'e')) {
    a->cmd_pos = a->cmd_len;
    handled = true;
  } else if (ctrl) {
    switch (low) {
    case 'b':
      a->cmd_pos = cmd_prev_boundary(a->cmd_line, a->cmd_pos);
      handled = true;
      break;
    case 'f':
      a->cmd_pos = cmd_next_boundary(a->cmd_line, a->cmd_pos, a->cmd_len);
      handled = true;
      break;
    case 'd':
      if (a->cmd_len == 0) {
        app_palette_close(a);
        return;
      }
      app_cmd_delete_range(
          a, a->cmd_pos,
          cmd_next_boundary(a->cmd_line, a->cmd_pos, a->cmd_len));
      handled = true;
      break;
    case 'h':
      app_cmd_delete_range(a, cmd_prev_boundary(a->cmd_line, a->cmd_pos),
                           a->cmd_pos);
      handled = true;
      break;
    case 'k':
      app_cmd_kill_range(a, a->cmd_pos, a->cmd_len);
      handled = true;
      break;
    case 'u':
      app_cmd_kill_range(a, 0, a->cmd_pos);
      handled = true;
      break;
    case 'y':
      app_cmd_yank(a);
      handled = true;
      break;
    default:
      break;
    }
  } else if (alt) {
    switch (low) {
    case 'b':
      a->cmd_pos = cmd_prev_word_start(a);
      handled = true;
      break;
    case 'f':
      a->cmd_pos = cmd_next_word_end(a);
      handled = true;
      break;
    case 'd':
      if (a->cmd_pos < a->cmd_len) {
        app_cmd_kill_range(a, a->cmd_pos, cmd_next_word_end(a));
        handled = true;
      }
      break;
    default:
      break;
    }
  }

  if (handled)
    a->swallow_text = true;
  a->dirty = true;
}

