#ifndef DTM_APP_INTERNAL_H
#define DTM_APP_INTERNAL_H

#include "dtm/app.h"
#include "dtm/backend.h"
#include "dtm/commands.h"
#include "dtm/keys.h"
#include "dtm/layout.h"
#include "dtm/pane.h"
#include "dtm/scene.h"

#include <ctype.h>
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <strings.h>
#include <unistd.h>
#include <wchar.h>
#include <xkbcommon/xkbcommon-keysyms.h>

typedef struct App App;
typedef struct PaneRt PaneRt;

enum {
  DRAG_NONE = 0,
  DRAG_DIVIDER,
  DRAG_PANE,
};

enum {
  PAL_COMMANDS = 0,
  PAL_ARGS,
  PAL_TEXT,
};


struct PaneRt {
  App *app;
  DtmTab *tab;
  DtmPane *pane;
  DtmPaneView *view;
  DtmViewHost host;
  char name[256];
};

struct App {
  DtmConfig *cfg;
  DtmLayout layout;
  DtmKeys keys;
  DtmBackend *be;
  DtmFont *font;
  DtmFont *ui_font;
  DtmScene scene;
  int win_w, win_h;
  int cell_w, cell_h;
  int ui_w, ui_h;
  float tab_scroll;
  bool running;
  bool dirty;
  bool zoom;
  DtmMode mode;

  double last_frame;
  double blink_phase;
  bool marquee_active;
  double marquee_pos;
  double marquee_hold;
  double start_time;
  float cur_x, cur_y;
  bool cur_init;
  float trail_x[8], trail_y[8];
  int trail_head;

  int mouse_x, mouse_y;
  bool mouse_down;
  DtmPaneView *mouse_view;
  int mouse_button;
  int drag_mode;
  DtmPane *drag_split;
  DtmSplitAxis drag_axis;
  PaneRt *drag_pane;
  DtmPane *drop_target;
  int drop_quad;
  uint64_t last_cfg_check;
  double last_present;
  bool swallow_text;
  bool tty_keys;
  char err[512];

  bool cmd_active;
  char cmd_line[256];
  int cmd_len, cmd_pos;
  char cmd_kill[256];
  int cmd_kill_len;

  bool palette_active;
  const DtmPaletteItem *pal_items[64];
  int pal_count;
  int pal_sel;
  int pal_mode;
  char pal_title[128];
  char pal_text[8192];
  int pal_text_scroll;
  char pal_ctx_label[192];
  char pal_ctx_desc[384];
  char pal_saved_query[256];
  const char *pal_menu;
  char pal_menu_title[128];
  char pal_menu_query[256];
  char last_command[256];

  DtmTheme theme_dark_saved;
  DtmTheme theme_light_saved;
  bool themes_loaded;
  bool dark_theme;
  char status_msg[512];
};

PaneRt *active_rt(App *a);
const char *view_display_name(PaneRt *rt);
void host_redraw(void *user);
void host_activity(void *user);
void app_clear_tab_attention(DtmTab *tab);
void rt_title(void *user, const char *title);
void rt_bell(void *user);
bool host_clip_get(void *user, char *buf, size_t cap);
bool host_clip_set(void *user, const char *text);
void app_free_rt(App *a, PaneRt *rt);
bool app_change_view(App *a, PaneRt *rt, const char *type, const char *arg);
PaneRt *spawn_view_rt(App *a, DtmTab *tab, DtmPane *pane, const char *spec);
int app_total_panes(App *a);
DtmTab *spawn_tab_spec(App *a, const char *spec);
DtmTab *spawn_tab(App *a);
DtmPane *app_split_pane(App *a, DtmTab *tab, DtmPane *leaf, DtmSplitAxis axis, const char *spec);
void app_update_title(App *a);
void relayout_leaf(DtmPane *p, void *user);
void app_relayout(App *a);
int count_leaf_panes(DtmPane *p);
int active_pane_number(DtmTab *tab);
void app_paste(App *a);
bool app_move_pane_drop(App *a, PaneRt *src, DtmPane *dst, int quad);
void app_close_rt(App *a, PaneRt *rt);
bool app_move_pane_to_tab(App *a, int dest_idx);
void collect_view(App *a, PaneRt *rt, void *user);
void pump_view(App *a, PaneRt *rt, void *user);
void flush_view(App *a, PaneRt *rt, void *user);
void check_dead(App *a, PaneRt *rt, void *user);
void each_pane_in(DtmPane *p, App *a, void (*fn)(App *, PaneRt *, void *), void *user);
void each_pane(App *a, void (*fn)(App *, PaneRt *, void *), void *user);
void app_poll_ptys(App *a);
int app_tab_bar_h(App *a);
int app_status_bar_h(App *a);
int app_view_name_h(App *a);
int app_gap_y(App *a);
float app_tab_width(App *a);
void app_tab_scroll_update(App *a, double dt);
int ui_advance(App *a, uint32_t cp, bool bold);
float draw_text(App *a, DtmScene *scene, float x, float y, const char *text, DtmColor color, bool bold);
void draw_border(App *a, PaneRt *rt, bool active);
void draw_cursor(App *a, PaneRt *rt);
void draw_tab_bar(App *a);
void draw_drag_overlays(App *a);
void draw_view_name(App *a, PaneRt *rt, bool active);
void app_build_scene(App *a);
void draw_status_bar(App *a);
void draw_text_hl(App *a, DtmScene *scene, float x, float y, const char *text, DtmColor base, DtmColor hl, const int *pos, int npos);
int cmd_width(App *a, const char *s, int n);
void app_action(App *a, const DtmAction *action);
void app_action_text(App *a, const char *text);
void app_forward_key(App *a, const DtmInputEvent *ev);
void app_handle_key(App *a, const DtmInputEvent *ev);
PaneRt *pane_at(App *a, int x, int y);
void focus_pane(App *a, PaneRt *rt);
bool tab_bar_click(App *a, int x, int y, uint8_t mods, int button);
void app_update_cursor(App *a);
void app_capture_mouse(App *a, bool enabled);
void drag_reset(App *a);
void app_handle_mouse(App *a, const DtmInputEvent *ev);
void app_handle_input(App *a, const DtmInputEvent *ev);
int cmd_prev_boundary(const char *s, int pos);
int cmd_next_boundary(const char *s, int pos, int len);
void app_cmd_insert_text(App *a, const char *text);
void app_cmd_delete_range(App *a, int start, int end);
void app_cmd_kill_range(App *a, int start, int end);
void app_cmd_yank(App *a);
bool cmd_word_char(unsigned char c);
int cmd_prev_word_start(App *a);
int cmd_prev_space_word_start(App *a);
int cmd_next_word_end(App *a);
int palette_match(const char *text, const char *query, int *pos, int maxpos, int *npos);
bool palette_is_last(const DtmPaletteItem *it, const char *last);
void palette_refilter(App *a);
void fmt_key_hint(const char *key, char *out, size_t cap);
void pal_host_apply(void *user, const char *action);
void pal_host_output(void *user, const char *text);
int pal_text_lines(App *a);
void app_palette_close(App *a);
void app_palette_enter(App *a, const DtmPaletteItem *item);
void app_palette_back(App *a);
void app_palette_execute_line(App *a, const char *line, const char *label, const char *title);
void draw_palette(App *a);
void app_palette_run(App *a);
void app_palette_open(App *a);
void app_cmd_key(App *a, const DtmInputEvent *ev);
bool theme_resolve(App *a, const char *path, char *out, size_t cap);
void app_load_themes(App *a);
void app_set_theme(App *a, bool dark);
bool app_fonts_load(App *a, char *err, size_t errsz);
void app_selftest_mouse(App *a);
void app_selftest_tabsend(App *a);
void app_selftest_manypanes(App *a);
void app_selftest_cef2(App *a);
void on_signal(int sig);
void app_animate(App *a, double now);
bool app_init(App *a, DtmConfig *cfg);
void app_shutdown(App *a);
int dtm_app_run(DtmConfig *cfg);

#endif
