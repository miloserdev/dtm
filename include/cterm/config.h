#ifndef CTERM_CONFIG_H
#define CTERM_CONFIG_H

#include "cterm/common.h"
#include "cterm/theme.h"

typedef enum {
    CT_ALIGN_LEFT = 0,
    CT_ALIGN_CENTER,
    CT_ALIGN_RIGHT,
} CtAlign;

typedef struct {
    char key[64];
    char mode[24];
    char action[256];
} CtKeybind;

typedef struct CtConfig {
    char backend[16];       /* auto | x11 | wayland | kmsdrm | fb | dri */
    char shell[256];        /* empty: $SHELL, then /bin/sh */
    char term[32];          /* TERM value for children */
    int scrollback;
    bool greeting;          /* animated greeting instead of the terminal */
    float greeting_speed;   /* animation steps per second */
    char greeting_gif[512]; /* animated gif for the greeting screen */
    char greeting_art[512]; /* deprecated .aascii frames (legacy) */

    char display_device[64];    /* auto or /dev/dri/cardN */
    char cef_root[512];         /* CEF distro root; empty: ./cef */
    char cef_library[512];      /* full path to libcef.so; empty: derive */
    char cef_resources[512];    /* resources dir; empty: derive */
    bool cef_toolbar;           /* address/back/forward toolbar */
    int cef_toolbar_height;     /* toolbar height in px */
    bool cef_popup_panes;       /* window.open -> pane beside the browser */
    bool cef_wheel_reverse;     /* invert wheel scrolling direction */
    float cef_wheel_step;       /* scroll pixels per wheel line */
    char cef_homepage[512];     /* url for cef panes opened without one */
    char cef_user_agent[256];   /* empty: browser default */
    char cef_proxy[256];        /* e.g. socks5://127.0.0.1:9050; empty: none */
    char cef_log_severity[16];  /* verbose|info|warning|error|disable */
    char cef_cache_path[512];   /* empty: /tmp/cterm-cef-<pid> */
    char cef_background[32];    /* #rrggbb[aa] page background */
    char display_connector[64]; /* auto or DP-1/eDP-1/... */
    char display_mode[64];      /* preferred, max, or WxH[@R] */
    float display_scale;        /* UI/font scale for fb/dri output */

    int width, height;
    char title[128];
    bool decorations;
    float opacity;          /* whole-window opacity 0..1 */
    int padding;
    int gap;
    int border_width;
    int tab_bar_height;
    bool show_tab_bar;
    int tab_width;
    bool tab_marquee;
    int status_bar_height;
    bool show_status_bar;
    bool show_view_names;
    CtAlign view_name_align;
    bool status_animation;

    char font_family[128];
    int font_size;
    int font_weight;        /* 100..900, CSS-style */
    float line_height;
    char ui_font_family[128];
    int ui_font_size;
    int ui_font_weight;
    float ui_font_line_height;

    CtColor bg, fg, cursor, selection;
    CtColor tabbar_bg, border, border_active;
    CtColor palette[16];

    char theme_dark_path[512];
    char theme_light_path[512];
    bool theme_dark;
    float min_contrast;
    CtTheme theme;

    float glow;             /* 0..1, cursor/border bloom */
    float glow_radius;      /* px */
    bool blur;              /* compositor background blur behind the window */
    bool cursor_blink;
    bool cursor_smooth;
    bool cursor_trail;
    float cursor_blink_rate;

    CtKeybind *keybinds;
    int nkeybinds;
    CtKeybind *tty_keybinds; /* extra bindings when cterm owns the console */
    int ntty_keybinds;

    char source_path[512];
    uint64_t source_mtime;
    uint64_t source_mtime_ns;
} CtConfig;

void ct_config_defaults(CtConfig *cfg);
bool ct_config_load(CtConfig *cfg, const char *path, char *err, size_t errsz);
bool ct_config_reload(CtConfig *cfg, char *err, size_t errsz);
bool ct_config_changed(const CtConfig *cfg);
void ct_config_reset_fallback(CtConfig *cfg);
bool ct_config_save_ui(CtConfig *cfg, char *err, size_t errsz);
void ct_config_free(CtConfig *cfg);
void ct_config_print(const CtConfig *cfg);

CtColor ct_config_palette_color(const CtConfig *cfg, int idx);
CtColor ct_config_resolve_color(const CtConfig *cfg, uint32_t color,
                                CtColor def);
void ct_config_apply_theme(CtConfig *cfg, const CtTheme *theme, bool dark);

#endif
