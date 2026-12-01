#include "app_internal.h"

static int focus_dx(CtActionId id)
{
    return id == CT_ACT_PANE_FOCUS_LEFT ? -1
           : id == CT_ACT_PANE_FOCUS_RIGHT ? 1 : 0;
}

static int focus_dy(CtActionId id)
{
    return id == CT_ACT_PANE_FOCUS_UP ? -1
           : id == CT_ACT_PANE_FOCUS_DOWN ? 1 : 0;
}

static int resize_dx(CtActionId id)
{
    return id == CT_ACT_PANE_RESIZE_LEFT ? -1
           : id == CT_ACT_PANE_RESIZE_RIGHT ? 1 : 0;
}

static int resize_dy(CtActionId id)
{
    return id == CT_ACT_PANE_RESIZE_UP ? -1
           : id == CT_ACT_PANE_RESIZE_DOWN ? 1 : 0;
}

static int scroll_lines(CtActionId id)
{
    switch (id) {
    case CT_ACT_SCROLL_UP: return 3;
    case CT_ACT_SCROLL_DOWN: return -3;
    case CT_ACT_SCROLL_PAGE_UP: return 20;
    case CT_ACT_SCROLL_PAGE_DOWN: return -20;
    case CT_ACT_SCROLL_TOP: return 100000;
    case CT_ACT_SCROLL_BOTTOM: return -100000;
    default: return 0;
    }
}

static void app_set_mode(App *a, CtMode mode)
{
    a->mode = mode;
    a->dirty = true;
}

void app_action(App *a, const CtAction *action)
{
    if (!a || !action || action->id == CT_ACT_NONE)
        return;
    CtTab *tab = ct_layout_active(&a->layout);

    switch (action->id) {
    case CT_ACT_MODE_PANE:
    case CT_ACT_MODE_TAB:
    case CT_ACT_MODE_RESIZE:
    case CT_ACT_MODE_SCROLL:
        app_set_mode(a, action->id == CT_ACT_MODE_PANE ? CT_MODE_PANE
                         : action->id == CT_ACT_MODE_TAB ? CT_MODE_TAB
                         : action->id == CT_ACT_MODE_RESIZE ? CT_MODE_RESIZE
                                                            : CT_MODE_SCROLL);
        return;
    case CT_ACT_MODE_EXIT:
        app_set_mode(a, CT_MODE_NORMAL);
        return;
    case CT_ACT_QUIT:
        a->running = false;
        return;
    case CT_ACT_COMMAND_OPEN:
        app_palette_open(a);
        return;
    case CT_ACT_THEME_DARK:
    case CT_ACT_THEME_LIGHT:
    case CT_ACT_THEME_TOGGLE: {
        bool dark = action->id == CT_ACT_THEME_DARK ||
                    (action->id == CT_ACT_THEME_TOGGLE && !a->dark_theme);
        app_set_theme(a, dark);
        char err[256] = {0};
        if (ct_config_save_ui(a->cfg, err, sizeof err))
            snprintf(a->status_msg, sizeof a->status_msg,
                     "theme %s (saved)", dark ? "dark" : "light");
        else
            snprintf(a->status_msg, sizeof a->status_msg,
                     "theme %s (not saved: %s)", dark ? "dark" : "light",
                     err);
        return;
    }
    case CT_ACT_BARS_TOGGLE: {
        a->cfg->show_tab_bar = !a->cfg->show_tab_bar;
        a->cfg->show_status_bar = !a->cfg->show_status_bar;
        char err[256] = {0};
        bool saved = ct_config_save_ui(a->cfg, err, sizeof err);
        snprintf(a->status_msg, sizeof a->status_msg, "bars %s%s",
                 a->cfg->show_tab_bar ? "shown" : "hidden",
                 saved ? " (saved)" : "");
        CT_LOG("bars %s; %s", a->cfg->show_tab_bar ? "shown" : "hidden",
               saved ? "saved to config" : err);
        app_relayout(a);
        a->dirty = true;
        return;
    }
    case CT_ACT_TABBAR_TOGGLE:
    case CT_ACT_STATUSBAR_TOGGLE:
    case CT_ACT_VIEWNAMES_TOGGLE: {
        bool is_tabs = action->id == CT_ACT_TABBAR_TOGGLE;
        bool is_status = action->id == CT_ACT_STATUSBAR_TOGGLE;
        if (is_tabs)
            a->cfg->show_tab_bar = !a->cfg->show_tab_bar;
        else if (is_status)
            a->cfg->show_status_bar = !a->cfg->show_status_bar;
        else
            a->cfg->show_view_names = !a->cfg->show_view_names;
        bool shown = is_tabs ? a->cfg->show_tab_bar
                     : is_status ? a->cfg->show_status_bar
                                 : a->cfg->show_view_names;
        const char *name = is_tabs ? "tab bar"
                           : is_status ? "status bar" : "view names";
        char err[256] = {0};
        bool saved = ct_config_save_ui(a->cfg, err, sizeof err);
        if (saved)
            snprintf(a->status_msg, sizeof a->status_msg, "%s %s (saved)",
                     name, shown ? "shown" : "hidden");
        else
            snprintf(a->status_msg, sizeof a->status_msg,
                     "%s %s (not saved: %s)", name,
                     shown ? "shown" : "hidden", err);
        CT_LOG("%s %s; %s", name, shown ? "shown" : "hidden",
               saved ? "saved to config" : err);
        app_relayout(a);
        a->dirty = true;
        return;
    }
    case CT_ACT_VIEW_RENAME:
    case CT_ACT_VIEW_AUTONAME: {
        PaneRt *rt = active_rt(a);
        if (!rt)
            return;
        if (action->id == CT_ACT_VIEW_AUTONAME) {
            rt->name[0] = '\0';
            snprintf(a->status_msg, sizeof a->status_msg,
                     "view name reset: %s", view_display_name(rt));
        } else {
            snprintf(rt->name, sizeof rt->name, "%s",
                     action->payload ? action->payload : "");
            snprintf(a->status_msg, sizeof a->status_msg, "view renamed: %s",
                     rt->name);
        }
        a->dirty = true;
        return;
    }
    case CT_ACT_VIEW_ALIGN: {
        CtAlign align = (CtAlign)ct_clampi(action->arg, CT_ALIGN_LEFT,
                                           CT_ALIGN_RIGHT);
        a->cfg->view_name_align = align;
        const char *name = align == CT_ALIGN_LEFT ? "left"
                           : align == CT_ALIGN_RIGHT ? "right" : "center";
        char err[256] = {0};
        bool saved = ct_config_save_ui(a->cfg, err, sizeof err);
        if (saved)
            snprintf(a->status_msg, sizeof a->status_msg,
                     "view names aligned %s (saved)", name);
        else
            snprintf(a->status_msg, sizeof a->status_msg,
                     "view names aligned %s (not saved: %s)", name, err);
        a->dirty = true;
        return;
    }
    case CT_ACT_VIEW_CHANGE: {
        PaneRt *rt = active_rt(a);
        if (!rt) {
            snprintf(a->status_msg, sizeof a->status_msg, "no active view");
            return;
        }
        const char *spec = action->payload;
        if (!spec || !*spec)
            return;
        const char *colon = strchr(spec, ':');
        char type[32];
        size_t n = colon ? (size_t)(colon - spec) : strlen(spec);
        if (n == 0 || n >= sizeof type) {
            snprintf(a->status_msg, sizeof a->status_msg,
                     "invalid view module");
            return;
        }
        memcpy(type, spec, n);
        type[n] = '\0';
        const char *arg = colon ? colon + 1 : NULL;
        if (arg && !*arg)
            arg = NULL;
        app_change_view(a, rt, type, arg);
        return;
    }
    case CT_ACT_VIEW_NAVIGATE: {
        PaneRt *rt = active_rt(a);
        const char *url = action->payload;
        if (!rt || !url || !*url) {
            snprintf(a->status_msg, sizeof a->status_msg, "no active view");
            return;
        }
        if (!rt->view->vt->navigate) {
            snprintf(a->status_msg, sizeof a->status_msg,
                     "view does not support navigation");
            return;
        }
        rt->view->vt->navigate(rt->view, url);
        snprintf(a->status_msg, sizeof a->status_msg, "navigate %s", url);
        return;
    }
    case CT_ACT_TAB_NEW: {
        const char *spec = action->payload;
        if (spawn_tab_spec(a, spec)) {
            a->zoom = false;
            app_relayout(a);
            app_update_title(a);
            a->dirty = true;
            CT_LOG("action: new tab (%d total)%s%s", a->layout.ntabs,
                   spec ? " " : "", spec ? spec : "");
        }
        return;
    }
    case CT_ACT_TAB_CLOSE: {
        int idx = a->layout.active;
        if (idx < 0)
            return;
        CtTab *closing = a->layout.tabs[idx];
        int total = count_leaf_panes(closing->root);
        CtPane **leaves =
            malloc(total ? (size_t)total * sizeof *leaves : sizeof *leaves);
        CtPane **stack =
            malloc(total ? (size_t)total * sizeof *stack : sizeof *stack);
        int n = 0;
        int sp = 0;
        if (leaves && stack) {
            if (closing->root)
                stack[sp++] = closing->root;
            while (sp > 0 && n < total) {
                CtPane *p = stack[--sp];
                if (p->leaf)
                    leaves[n++] = p;
                else {
                    if (p->b)
                        stack[sp++] = p->b;
                    if (p->a)
                        stack[sp++] = p->a;
                }
            }
        }
        for (int i = 0; i < n; i++) {
            if (leaves[i]->data) {
                app_free_rt(a, leaves[i]->data);
                leaves[i]->data = NULL;
            }
        }
        free(leaves);
        free(stack);
        ct_layout_tab_close(&a->layout, idx);
        a->zoom = false;
        CT_LOG("action: close tab (%d left)", a->layout.ntabs);
        if (a->layout.ntabs == 0) {
            a->running = false;
            return;
        }
        app_relayout(a);
        app_update_title(a);
        a->dirty = true;
        return;
    }
    case CT_ACT_TAB_NEXT:
    case CT_ACT_TAB_PREV:
        ct_layout_tab_next(&a->layout,
                           action->id == CT_ACT_TAB_NEXT ? 1 : -1);
        app_clear_tab_attention(ct_layout_active(&a->layout));
        a->zoom = false;
        app_relayout(a);
        app_update_title(a);
        a->dirty = true;
        return;
    case CT_ACT_TAB_SEND: {
        app_move_pane_to_tab(a, action->arg - 1);
        return;
    }
    case CT_ACT_VIEW_BACK:
    case CT_ACT_VIEW_FORWARD:
    case CT_ACT_VIEW_RELOAD: {
        PaneRt *rt = active_rt(a);
        if (!rt || !rt->view->vt->command) {
            snprintf(a->status_msg, sizeof a->status_msg,
                     "view does not support this command");
            return;
        }
        const char *cmd = action->id == CT_ACT_VIEW_BACK
                              ? "back"
                              : action->id == CT_ACT_VIEW_FORWARD ? "forward"
                                                                  : "reload";
        rt->view->vt->command(rt->view, cmd);
        return;
    }
    case CT_ACT_TAB_SELECT: {
        int idx = action->arg - 1;
        ct_layout_tab_select(&a->layout, idx);
        app_clear_tab_attention(ct_layout_active(&a->layout));
        a->zoom = false;
        app_relayout(a);
        app_update_title(a);
        a->dirty = true;
        return;
    }
    default:
        break;
    }

    if (!tab)
        return;

    switch (action->id) {
    case CT_ACT_PANE_SPLIT_H:
    case CT_ACT_PANE_SPLIT_V: {
        bool horizontal = action->id == CT_ACT_PANE_SPLIT_H;
        CtSplitAxis axis = horizontal ? CT_SPLIT_X : CT_SPLIT_Y;
        if (!app_split_pane(a, tab, tab->active, axis, action->payload))
            return;
        a->zoom = false;
        app_relayout(a);
        app_update_title(a);
        a->dirty = true;
        CT_LOG("action: split %s (%s)", horizontal ? "horizontal" : "vertical",
               action->payload ? action->payload : "terminal");
        return;
    }
    case CT_ACT_PANE_CLOSE: {
        PaneRt *rt = active_rt(a);
        if (rt) {
            CT_LOG("action: close pane");
            app_close_rt(a, rt);
        }
        return;
    }
    case CT_ACT_PANE_ZOOM:
        a->zoom = !a->zoom;
        app_relayout(a);
        a->dirty = true;
        return;
    case CT_ACT_PANE_NEXT:
    case CT_ACT_PANE_PREV:
        ct_layout_cycle_focus(tab, action->id == CT_ACT_PANE_NEXT ? 1 : -1);
        app_clear_tab_attention(tab);
        app_relayout(a);
        app_update_title(a);
        a->dirty = true;
        return;
    case CT_ACT_PANE_FOCUS_LEFT:
    case CT_ACT_PANE_FOCUS_RIGHT:
    case CT_ACT_PANE_FOCUS_UP:
    case CT_ACT_PANE_FOCUS_DOWN:
        if (a->zoom) {
            a->zoom = false;
            app_relayout(a);
            a->dirty = true;
            return;
        }
        ct_layout_focus_dir(tab, tab->active, focus_dx(action->id),
                            focus_dy(action->id));
        app_clear_tab_attention(tab);
        a->zoom = false;
        app_relayout(a);
        app_update_title(a);
        a->dirty = true;
        return;
    case CT_ACT_PANE_RESIZE_LEFT:
    case CT_ACT_PANE_RESIZE_RIGHT:
    case CT_ACT_PANE_RESIZE_UP:
    case CT_ACT_PANE_RESIZE_DOWN:
        if (a->zoom)
            return;
        ct_layout_resize_pane(tab, tab->active, resize_dx(action->id),
                              resize_dy(action->id), 0.03f);
        app_relayout(a);
        a->dirty = true;
        return;
    case CT_ACT_SCROLL_UP:
    case CT_ACT_SCROLL_DOWN:
    case CT_ACT_SCROLL_PAGE_UP:
    case CT_ACT_SCROLL_PAGE_DOWN:
    case CT_ACT_SCROLL_TOP:
    case CT_ACT_SCROLL_BOTTOM: {
        PaneRt *rt = active_rt(a);
        if (!rt || !rt->view || !rt->view->vt->scroll)
            return;
        int lines = scroll_lines(action->id);
        if (lines)
            rt->view->vt->scroll(rt->view, lines, a->mouse_x, a->mouse_y);
        a->dirty = true;
        return;
    }
    case CT_ACT_CLIPBOARD_PASTE:
        app_paste(a);
        return;
    case CT_ACT_CLIPBOARD_COPY: {
        PaneRt *rt = active_rt(a);
        if (rt && rt->view && rt->view->vt->selection) {
            char *text = rt->view->vt->selection(rt->view);
            if (text && *text) {
                bool ok = a->be->clipboard_set &&
                          a->be->clipboard_set(a->be, text);
                if (ok)
                    CT_LOG("copied %zu bytes", strlen(text));
                else
                    CT_WARN("clipboard is not available");
            } else {
                CT_LOG("copy: no selection");
            }
            free(text);
        } else {
            CT_LOG("copy: no selection");
        }
        return;
    }
    default:
        CT_WARN("unhandled action '%s'", ct_action_name(action->id));
        break;
    }
}

void app_action_text(App *a, const char *text)
{
    CtAction action;
    if (!ct_action_parse(text, &action)) {
        CT_WARN("unknown action '%s'", text ? text : "");
        return;
    }
    app_action(a, &action);
}
