#include "cterm/actions.h"

#include <strings.h>

typedef struct {
    const char *name;
    CtActionId id;
} ActionName;

static const ActionName k_actions[] = {
    {"quit", CT_ACT_QUIT},
    {"command.open", CT_ACT_COMMAND_OPEN},
    {"theme.dark", CT_ACT_THEME_DARK},
    {"theme.light", CT_ACT_THEME_LIGHT},
    {"theme.toggle", CT_ACT_THEME_TOGGLE},
    {"tab.new", CT_ACT_TAB_NEW},
    {"tab.close", CT_ACT_TAB_CLOSE},
    {"tab.next", CT_ACT_TAB_NEXT},
    {"tab.prev", CT_ACT_TAB_PREV},
    {"tab.select", CT_ACT_TAB_SELECT},
    {"pane.split_horizontal", CT_ACT_PANE_SPLIT_H},
    {"pane.split_vertical", CT_ACT_PANE_SPLIT_V},
    {"pane.close", CT_ACT_PANE_CLOSE},
    {"pane.zoom", CT_ACT_PANE_ZOOM},
    {"pane.next", CT_ACT_PANE_NEXT},
    {"pane.prev", CT_ACT_PANE_PREV},
    {"pane.focus_left", CT_ACT_PANE_FOCUS_LEFT},
    {"pane.focus_right", CT_ACT_PANE_FOCUS_RIGHT},
    {"pane.focus_up", CT_ACT_PANE_FOCUS_UP},
    {"pane.focus_down", CT_ACT_PANE_FOCUS_DOWN},
    {"pane.resize_left", CT_ACT_PANE_RESIZE_LEFT},
    {"pane.resize_right", CT_ACT_PANE_RESIZE_RIGHT},
    {"pane.resize_up", CT_ACT_PANE_RESIZE_UP},
    {"pane.resize_down", CT_ACT_PANE_RESIZE_DOWN},
    {"scroll.up", CT_ACT_SCROLL_UP},
    {"scroll.down", CT_ACT_SCROLL_DOWN},
    {"scroll.page_up", CT_ACT_SCROLL_PAGE_UP},
    {"scroll.page_down", CT_ACT_SCROLL_PAGE_DOWN},
    {"scroll.top", CT_ACT_SCROLL_TOP},
    {"scroll.bottom", CT_ACT_SCROLL_BOTTOM},
    {"clipboard.copy", CT_ACT_CLIPBOARD_COPY},
    {"clipboard.paste", CT_ACT_CLIPBOARD_PASTE},
    {"mode.pane", CT_ACT_MODE_PANE},
    {"mode.tab", CT_ACT_MODE_TAB},
    {"mode.resize", CT_ACT_MODE_RESIZE},
    {"mode.scroll", CT_ACT_MODE_SCROLL},
    {"mode.exit", CT_ACT_MODE_EXIT},
    {"tabbar.toggle", CT_ACT_TABBAR_TOGGLE},
    {"statusbar.toggle", CT_ACT_STATUSBAR_TOGGLE},
    {"viewnames.toggle", CT_ACT_VIEWNAMES_TOGGLE},
    {"view.rename", CT_ACT_VIEW_RENAME},
    {"view.autoname", CT_ACT_VIEW_AUTONAME},
    {"view.align", CT_ACT_VIEW_ALIGN},
    {"view.change", CT_ACT_VIEW_CHANGE},
    {"view.navigate", CT_ACT_VIEW_NAVIGATE},
    {"view.back", CT_ACT_VIEW_BACK},
    {"view.forward", CT_ACT_VIEW_FORWARD},
    {"view.reload", CT_ACT_VIEW_RELOAD},
    {"tab.send", CT_ACT_TAB_SEND},
    {"bars.toggle", CT_ACT_BARS_TOGGLE},
};

const char *ct_mode_name(CtMode mode)
{
    switch (mode) {
    case CT_MODE_NORMAL: return "normal";
    case CT_MODE_PANE: return "pane";
    case CT_MODE_TAB: return "tab";
    case CT_MODE_RESIZE: return "resize";
    case CT_MODE_SCROLL: return "scroll";
    default: return "normal";
    }
}

CtMode ct_mode_from_name(const char *name, CtMode fallback)
{
    if (!name)
        return fallback;
    for (int i = 0; i <= CT_MODE_SCROLL; i++)
        if (strcasecmp(name, ct_mode_name((CtMode)i)) == 0)
            return (CtMode)i;
    return fallback;
}

const char *ct_action_name(CtActionId id)
{
    for (size_t i = 0; i < CT_ARRAY_LEN(k_actions); i++)
        if (k_actions[i].id == id)
            return k_actions[i].name;
    return "none";
}

bool ct_action_parse(const char *text, CtAction *out)
{
    if (!out)
        return false;
    memset(out, 0, sizeof *out);
    out->id = CT_ACT_NONE;
    if (!text || !*text)
        return false;

    const char *sep = strpbrk(text, ":@");
    size_t n = sep ? (size_t)(sep - text) : strlen(text);
    if (n == 0 || n >= 64)
        return false;
    char base[64];
    memcpy(base, text, n);
    base[n] = '\0';

    for (size_t i = 0; i < CT_ARRAY_LEN(k_actions); i++) {
        if (strcmp(base, k_actions[i].name) != 0)
            continue;
        out->id = k_actions[i].id;
        if (!sep)
            return true;
        if ((out->id == CT_ACT_TAB_SELECT || out->id == CT_ACT_TAB_SEND) &&
            *sep == ':') {
            out->arg = atoi(sep + 1);
        } else if (out->id == CT_ACT_VIEW_ALIGN && *sep == '@') {
            const char *a = sep + 1;
            out->arg = strcasecmp(a, "left") == 0 ? CT_ALIGN_LEFT
                       : strcasecmp(a, "right") == 0 ? CT_ALIGN_RIGHT
                                                     : CT_ALIGN_CENTER;
        } else if (*sep == '@' && sep[1]) {
            out->payload = sep + 1;
        }
        return true;
    }
    return false;
}

bool ct_action_is_repeatable(const CtAction *action)
{
    if (!action)
        return false;
    switch (action->id) {
    case CT_ACT_PANE_FOCUS_LEFT:
    case CT_ACT_PANE_FOCUS_RIGHT:
    case CT_ACT_PANE_FOCUS_UP:
    case CT_ACT_PANE_FOCUS_DOWN:
    case CT_ACT_PANE_RESIZE_LEFT:
    case CT_ACT_PANE_RESIZE_RIGHT:
    case CT_ACT_PANE_RESIZE_UP:
    case CT_ACT_PANE_RESIZE_DOWN:
    case CT_ACT_SCROLL_UP:
    case CT_ACT_SCROLL_DOWN:
    case CT_ACT_SCROLL_PAGE_UP:
    case CT_ACT_SCROLL_PAGE_DOWN:
    case CT_ACT_SCROLL_TOP:
    case CT_ACT_SCROLL_BOTTOM:
        return true;
    default:
        return false;
    }
}
