#ifndef CTERM_THEME_H
#define CTERM_THEME_H

#include "cterm/common.h"

typedef struct {
    bool is_light;
    CtColor bg, fg, cursor, selection;
    CtColor palette[16];
    CtColor tabbar_bg;
    CtColor tab_active_bg, tab_inactive_bg;
    CtColor tab_active_fg, tab_inactive_fg;
    CtColor tab_border, tab_active_border;
    CtColor border, border_active;
    CtColor quick_bg, quick_fg, quick_muted;
    CtColor quick_border;
    CtColor quick_input_bg, quick_input_fg, quick_input_border;
    CtColor quick_sel_bg, quick_sel_fg;
    CtColor quick_match, quick_match_sel;
    CtColor shadow;
    CtColor status_bg, status_fg, status_accent, status_border;
} CtTheme;

void ct_theme_default_dark(CtTheme *t);
void ct_theme_default_light(CtTheme *t);
bool ct_theme_load_vscode(const char *path, bool fallback_light, CtTheme *t,
                          char *err, size_t errsz);

#endif
