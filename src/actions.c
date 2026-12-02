#include "dtm/actions.h"

#include <strings.h>

typedef struct {
    const char *name;
    DtmActionId id;
} ActionName;

static const ActionName k_actions[] = {
    {"quit", DTM_ACT_QUIT},
    {"command.open", DTM_ACT_COMMAND_OPEN},
    {"theme.dark", DTM_ACT_THEME_DARK},
    {"theme.light", DTM_ACT_THEME_LIGHT},
    {"theme.toggle", DTM_ACT_THEME_TOGGLE},
    {"tab.new", DTM_ACT_TAB_NEW},
    {"tab.close", DTM_ACT_TAB_CLOSE},
    {"tab.next", DTM_ACT_TAB_NEXT},
    {"tab.prev", DTM_ACT_TAB_PREV},
    {"tab.select", DTM_ACT_TAB_SELECT},
    {"pane.split_horizontal", DTM_ACT_PANE_SPLIT_H},
    {"pane.split_vertical", DTM_ACT_PANE_SPLIT_V},
    {"pane.close", DTM_ACT_PANE_CLOSE},
    {"pane.zoom", DTM_ACT_PANE_ZOOM},
    {"pane.next", DTM_ACT_PANE_NEXT},
    {"pane.prev", DTM_ACT_PANE_PREV},
    {"pane.focus_left", DTM_ACT_PANE_FOCUS_LEFT},
    {"pane.focus_right", DTM_ACT_PANE_FOCUS_RIGHT},
    {"pane.focus_up", DTM_ACT_PANE_FOCUS_UP},
    {"pane.focus_down", DTM_ACT_PANE_FOCUS_DOWN},
    {"pane.resize_left", DTM_ACT_PANE_RESIZE_LEFT},
    {"pane.resize_right", DTM_ACT_PANE_RESIZE_RIGHT},
    {"pane.resize_up", DTM_ACT_PANE_RESIZE_UP},
    {"pane.resize_down", DTM_ACT_PANE_RESIZE_DOWN},
    {"scroll.up", DTM_ACT_SCROLL_UP},
    {"scroll.down", DTM_ACT_SCROLL_DOWN},
    {"scroll.page_up", DTM_ACT_SCROLL_PAGE_UP},
    {"scroll.page_down", DTM_ACT_SCROLL_PAGE_DOWN},
    {"scroll.top", DTM_ACT_SCROLL_TOP},
    {"scroll.bottom", DTM_ACT_SCROLL_BOTTOM},
    {"clipboard.copy", DTM_ACT_CLIPBOARD_COPY},
    {"clipboard.paste", DTM_ACT_CLIPBOARD_PASTE},
    {"mode.pane", DTM_ACT_MODE_PANE},
    {"mode.tab", DTM_ACT_MODE_TAB},
    {"mode.resize", DTM_ACT_MODE_RESIZE},
    {"mode.scroll", DTM_ACT_MODE_SCROLL},
    {"mode.exit", DTM_ACT_MODE_EXIT},
    {"tabbar.toggle", DTM_ACT_TABBAR_TOGGLE},
    {"statusbar.toggle", DTM_ACT_STATUSBAR_TOGGLE},
    {"viewnames.toggle", DTM_ACT_VIEWNAMES_TOGGLE},
    {"view.rename", DTM_ACT_VIEW_RENAME},
    {"view.autoname", DTM_ACT_VIEW_AUTONAME},
    {"view.align", DTM_ACT_VIEW_ALIGN},
    {"view.change", DTM_ACT_VIEW_CHANGE},
    {"view.navigate", DTM_ACT_VIEW_NAVIGATE},
    {"view.back", DTM_ACT_VIEW_BACK},
    {"view.forward", DTM_ACT_VIEW_FORWARD},
    {"view.reload", DTM_ACT_VIEW_RELOAD},
    {"tab.send", DTM_ACT_TAB_SEND},
    {"bars.toggle", DTM_ACT_BARS_TOGGLE},
};

const char *dtm_mode_name(DtmMode mode)
{
    switch (mode) {
    case DTM_MODE_NORMAL: return "normal";
    case DTM_MODE_PANE: return "pane";
    case DTM_MODE_TAB: return "tab";
    case DTM_MODE_RESIZE: return "resize";
    case DTM_MODE_SCROLL: return "scroll";
    default: return "normal";
    }
}

DtmMode dtm_mode_from_name(const char *name, DtmMode fallback)
{
    if (!name)
        return fallback;
    for (int i = 0; i <= DTM_MODE_SCROLL; i++)
        if (strcasecmp(name, dtm_mode_name((DtmMode)i)) == 0)
            return (DtmMode)i;
    return fallback;
}

const char *dtm_action_name(DtmActionId id)
{
    for (size_t i = 0; i < DTM_ARRAY_LEN(k_actions); i++)
        if (k_actions[i].id == id)
            return k_actions[i].name;
    return "none";
}

bool dtm_action_parse(const char *text, DtmAction *out)
{
    if (!out)
        return false;
    memset(out, 0, sizeof *out);
    out->id = DTM_ACT_NONE;
    if (!text || !*text)
        return false;

    const char *sep = strpbrk(text, ":@");
    size_t n = sep ? (size_t)(sep - text) : strlen(text);
    if (n == 0 || n >= 64)
        return false;
    char base[64];
    memcpy(base, text, n);
    base[n] = '\0';

    for (size_t i = 0; i < DTM_ARRAY_LEN(k_actions); i++) {
        if (strcmp(base, k_actions[i].name) != 0)
            continue;
        out->id = k_actions[i].id;
        if (!sep)
            return true;
        if ((out->id == DTM_ACT_TAB_SELECT || out->id == DTM_ACT_TAB_SEND) &&
            *sep == ':') {
            out->arg = atoi(sep + 1);
        } else if (out->id == DTM_ACT_VIEW_ALIGN && *sep == '@') {
            const char *a = sep + 1;
            out->arg = strcasecmp(a, "left") == 0 ? DTM_ALIGN_LEFT
                       : strcasecmp(a, "right") == 0 ? DTM_ALIGN_RIGHT
                                                     : DTM_ALIGN_CENTER;
        } else if (*sep == '@' && sep[1]) {
            out->payload = sep + 1;
        }
        return true;
    }
    return false;
}

bool dtm_action_is_repeatable(const DtmAction *action)
{
    if (!action)
        return false;
    switch (action->id) {
    case DTM_ACT_PANE_FOCUS_LEFT:
    case DTM_ACT_PANE_FOCUS_RIGHT:
    case DTM_ACT_PANE_FOCUS_UP:
    case DTM_ACT_PANE_FOCUS_DOWN:
    case DTM_ACT_PANE_RESIZE_LEFT:
    case DTM_ACT_PANE_RESIZE_RIGHT:
    case DTM_ACT_PANE_RESIZE_UP:
    case DTM_ACT_PANE_RESIZE_DOWN:
    case DTM_ACT_SCROLL_UP:
    case DTM_ACT_SCROLL_DOWN:
    case DTM_ACT_SCROLL_PAGE_UP:
    case DTM_ACT_SCROLL_PAGE_DOWN:
    case DTM_ACT_SCROLL_TOP:
    case DTM_ACT_SCROLL_BOTTOM:
        return true;
    default:
        return false;
    }
}
