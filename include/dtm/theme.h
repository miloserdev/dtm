#ifndef DTM_THEME_H
#define DTM_THEME_H

#include "dtm/common.h"

typedef struct {
    bool is_light;
    DtmColor bg, fg, cursor, selection;
    DtmColor palette[16];
    DtmColor tabbar_bg;
    DtmColor tab_active_bg, tab_inactive_bg;
    DtmColor tab_active_fg, tab_inactive_fg;
    DtmColor tab_border, tab_active_border;
    DtmColor border, border_active;
    DtmColor quick_bg, quick_fg, quick_muted;
    DtmColor quick_border;
    DtmColor quick_input_bg, quick_input_fg, quick_input_border;
    DtmColor quick_sel_bg, quick_sel_fg;
    DtmColor quick_match, quick_match_sel;
    DtmColor shadow;
    DtmColor status_bg, status_fg, status_accent, status_border;
} DtmTheme;

void dtm_theme_default_dark(DtmTheme *t);
void dtm_theme_default_light(DtmTheme *t);
bool dtm_theme_load_vscode(const char *path, bool fallback_light, DtmTheme *t,
                          char *err, size_t errsz);

#endif
