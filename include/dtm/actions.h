#ifndef DTM_ACTIONS_H
#define DTM_ACTIONS_H

#include "dtm/common.h"
#include "dtm/config.h"

typedef enum {
    DTM_MODE_NORMAL = 0,
    DTM_MODE_PANE,
    DTM_MODE_TAB,
    DTM_MODE_RESIZE,
    DTM_MODE_SCROLL,
} DtmMode;

typedef enum {
    DTM_ACT_NONE = 0,
    DTM_ACT_QUIT,
    DTM_ACT_COMMAND_OPEN,
    DTM_ACT_THEME_DARK,
    DTM_ACT_THEME_LIGHT,
    DTM_ACT_THEME_TOGGLE,
    DTM_ACT_TAB_NEW,
    DTM_ACT_TAB_CLOSE,
    DTM_ACT_TAB_NEXT,
    DTM_ACT_TAB_PREV,
    DTM_ACT_TAB_SELECT,
    DTM_ACT_PANE_SPLIT_H,
    DTM_ACT_PANE_SPLIT_V,
    DTM_ACT_PANE_CLOSE,
    DTM_ACT_PANE_ZOOM,
    DTM_ACT_PANE_NEXT,
    DTM_ACT_PANE_PREV,
    DTM_ACT_PANE_FOCUS_LEFT,
    DTM_ACT_PANE_FOCUS_RIGHT,
    DTM_ACT_PANE_FOCUS_UP,
    DTM_ACT_PANE_FOCUS_DOWN,
    DTM_ACT_PANE_RESIZE_LEFT,
    DTM_ACT_PANE_RESIZE_RIGHT,
    DTM_ACT_PANE_RESIZE_UP,
    DTM_ACT_PANE_RESIZE_DOWN,
    DTM_ACT_SCROLL_UP,
    DTM_ACT_SCROLL_DOWN,
    DTM_ACT_SCROLL_PAGE_UP,
    DTM_ACT_SCROLL_PAGE_DOWN,
    DTM_ACT_SCROLL_TOP,
    DTM_ACT_SCROLL_BOTTOM,
    DTM_ACT_CLIPBOARD_COPY,
    DTM_ACT_CLIPBOARD_PASTE,
    DTM_ACT_MODE_PANE,
    DTM_ACT_MODE_TAB,
    DTM_ACT_MODE_RESIZE,
    DTM_ACT_MODE_SCROLL,
    DTM_ACT_MODE_EXIT,
    DTM_ACT_TABBAR_TOGGLE,
    DTM_ACT_STATUSBAR_TOGGLE,
    DTM_ACT_VIEWNAMES_TOGGLE,
    DTM_ACT_VIEW_RENAME,
    DTM_ACT_VIEW_AUTONAME,
    DTM_ACT_VIEW_ALIGN,
    DTM_ACT_VIEW_CHANGE,
    DTM_ACT_VIEW_NAVIGATE,
    DTM_ACT_VIEW_BACK,
    DTM_ACT_VIEW_FORWARD,
    DTM_ACT_VIEW_RELOAD,
    DTM_ACT_TAB_SEND,
    DTM_ACT_BARS_TOGGLE,
} DtmActionId;

typedef struct {
    DtmActionId id;
    int arg;              /* tab index, direction, alignment */
    const char *payload;  /* borrowed path/name/spec for boundary actions */
} DtmAction;

const char *dtm_mode_name(DtmMode mode);
DtmMode dtm_mode_from_name(const char *name, DtmMode fallback);
const char *dtm_action_name(DtmActionId id);
bool dtm_action_parse(const char *text, DtmAction *out);
bool dtm_action_is_repeatable(const DtmAction *action);

#endif
