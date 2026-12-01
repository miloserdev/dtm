#ifndef CTERM_ACTIONS_H
#define CTERM_ACTIONS_H

#include "cterm/common.h"
#include "cterm/config.h"

typedef enum {
    CT_MODE_NORMAL = 0,
    CT_MODE_PANE,
    CT_MODE_TAB,
    CT_MODE_RESIZE,
    CT_MODE_SCROLL,
} CtMode;

typedef enum {
    CT_ACT_NONE = 0,
    CT_ACT_QUIT,
    CT_ACT_COMMAND_OPEN,
    CT_ACT_THEME_DARK,
    CT_ACT_THEME_LIGHT,
    CT_ACT_THEME_TOGGLE,
    CT_ACT_TAB_NEW,
    CT_ACT_TAB_CLOSE,
    CT_ACT_TAB_NEXT,
    CT_ACT_TAB_PREV,
    CT_ACT_TAB_SELECT,
    CT_ACT_PANE_SPLIT_H,
    CT_ACT_PANE_SPLIT_V,
    CT_ACT_PANE_CLOSE,
    CT_ACT_PANE_ZOOM,
    CT_ACT_PANE_NEXT,
    CT_ACT_PANE_PREV,
    CT_ACT_PANE_FOCUS_LEFT,
    CT_ACT_PANE_FOCUS_RIGHT,
    CT_ACT_PANE_FOCUS_UP,
    CT_ACT_PANE_FOCUS_DOWN,
    CT_ACT_PANE_RESIZE_LEFT,
    CT_ACT_PANE_RESIZE_RIGHT,
    CT_ACT_PANE_RESIZE_UP,
    CT_ACT_PANE_RESIZE_DOWN,
    CT_ACT_SCROLL_UP,
    CT_ACT_SCROLL_DOWN,
    CT_ACT_SCROLL_PAGE_UP,
    CT_ACT_SCROLL_PAGE_DOWN,
    CT_ACT_SCROLL_TOP,
    CT_ACT_SCROLL_BOTTOM,
    CT_ACT_CLIPBOARD_COPY,
    CT_ACT_CLIPBOARD_PASTE,
    CT_ACT_MODE_PANE,
    CT_ACT_MODE_TAB,
    CT_ACT_MODE_RESIZE,
    CT_ACT_MODE_SCROLL,
    CT_ACT_MODE_EXIT,
    CT_ACT_TABBAR_TOGGLE,
    CT_ACT_STATUSBAR_TOGGLE,
    CT_ACT_VIEWNAMES_TOGGLE,
    CT_ACT_VIEW_RENAME,
    CT_ACT_VIEW_AUTONAME,
    CT_ACT_VIEW_ALIGN,
    CT_ACT_VIEW_CHANGE,
    CT_ACT_VIEW_NAVIGATE,
    CT_ACT_VIEW_BACK,
    CT_ACT_VIEW_FORWARD,
    CT_ACT_VIEW_RELOAD,
    CT_ACT_TAB_SEND,
    CT_ACT_BARS_TOGGLE,
} CtActionId;

typedef struct {
    CtActionId id;
    int arg;              /* tab index, direction, alignment */
    const char *payload;  /* borrowed path/name/spec for boundary actions */
} CtAction;

const char *ct_mode_name(CtMode mode);
CtMode ct_mode_from_name(const char *name, CtMode fallback);
const char *ct_action_name(CtActionId id);
bool ct_action_parse(const char *text, CtAction *out);
bool ct_action_is_repeatable(const CtAction *action);

#endif
