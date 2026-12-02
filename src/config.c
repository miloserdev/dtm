#include "dtm/config.h"
#include "dtm/grid.h"

#include <cjson/cJSON.h>
#include <errno.h>
#include <limits.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

static const DtmKeybind k_default_keybinds[] = {
    {"alt+x", "normal", "command.open"},
    {"ctrl+shift+p", "normal", "command.open"},
    {"f6", "normal", "theme.toggle"},
    {"ctrl+shift+b", "normal", "tabbar.toggle"},
    {"ctrl+shift+j", "normal", "statusbar.toggle"},
    {"ctrl+shift+n", "normal", "viewnames.toggle"},
    {"ctrl+shift+t", "normal", "tab.new"},
    {"ctrl+shift+q", "normal", "quit"},
    {"ctrl+shift+c", "normal", "clipboard.copy"},
    {"ctrl+shift+v", "normal", "clipboard.paste"},
    {"ctrl+shift+z", "normal", "pane.zoom"},
    {"ctrl+shift+right", "normal", "tab.next"},
    {"ctrl+shift+left", "normal", "tab.prev"},

    {"alt+left", "normal", "pane.focus_left"},
    {"alt+right", "normal", "pane.focus_right"},
    {"alt+up", "normal", "pane.focus_up"},
    {"alt+down", "normal", "pane.focus_down"},
    {"ctrl+tab", "normal", "pane.next"},
    {"ctrl+shift+tab", "normal", "pane.prev"},
    {"alt+pageup", "normal", "pane.prev"},
    {"alt+pagedown", "normal", "pane.next"},
    {"alt+h", "normal", "pane.split_horizontal"},
    {"alt+v", "normal", "pane.split_vertical"},
    {"alt+w", "normal", "pane.close"},

    {"ctrl+p", "normal", "mode.pane"},
    {"ctrl+t", "normal", "mode.tab"},
    {"ctrl+n", "normal", "mode.resize"},

    {"shift+pageup", "normal", "scroll.page_up"},
    {"shift+pagedown", "normal", "scroll.page_down"},

    {"h", "pane", "pane.focus_left"},
    {"alt+x", "pane", "command.open"},
    {"ctrl+tab", "pane", "pane.next"},
    {"ctrl+shift+tab", "pane", "pane.prev"},
    {"f6", "pane", "theme.toggle"},
    {"ctrl+shift+b", "pane", "tabbar.toggle"},
    {"ctrl+shift+j", "pane", "statusbar.toggle"},
    {"ctrl+shift+n", "pane", "viewnames.toggle"},
    {"tab", "pane", "pane.next"},
    {"shift+tab", "pane", "pane.prev"},
    {"j", "pane", "pane.focus_down"},
    {"k", "pane", "pane.focus_up"},
    {"l", "pane", "pane.focus_right"},
    {"n", "pane", "pane.split_horizontal"},
    {"v", "pane", "pane.split_vertical"},
    {"x", "pane", "pane.close"},
    {"z", "pane", "pane.zoom"},
    {"r", "pane", "mode.resize"},
    {"t", "pane", "mode.tab"},
    {"s", "pane", "mode.scroll"},
    {"escape", "pane", "mode.exit"},
    {"q", "pane", "mode.exit"},

    {"n", "tab", "tab.new"},
    {"alt+x", "tab", "command.open"},
    {"ctrl+tab", "tab", "pane.next"},
    {"ctrl+shift+tab", "tab", "pane.prev"},
    {"f6", "tab", "theme.toggle"},
    {"ctrl+shift+b", "tab", "tabbar.toggle"},
    {"ctrl+shift+j", "tab", "statusbar.toggle"},
    {"ctrl+shift+n", "tab", "viewnames.toggle"},
    {"x", "tab", "tab.close"},
    {"h", "tab", "tab.prev"},
    {"l", "tab", "tab.next"},
    {"1", "tab", "tab.select:1"},
    {"2", "tab", "tab.select:2"},
    {"3", "tab", "tab.select:3"},
    {"4", "tab", "tab.select:4"},
    {"5", "tab", "tab.select:5"},
    {"6", "tab", "tab.select:6"},
    {"7", "tab", "tab.select:7"},
    {"8", "tab", "tab.select:8"},
    {"9", "tab", "tab.select:9"},
    {"escape", "tab", "mode.exit"},
    {"q", "tab", "mode.exit"},

    {"h", "resize", "pane.resize_left"},
    {"alt+x", "resize", "command.open"},
    {"ctrl+tab", "resize", "pane.next"},
    {"ctrl+shift+tab", "resize", "pane.prev"},
    {"f6", "resize", "theme.toggle"},
    {"ctrl+shift+b", "resize", "tabbar.toggle"},
    {"ctrl+shift+j", "resize", "statusbar.toggle"},
    {"ctrl+shift+n", "resize", "viewnames.toggle"},
    {"l", "resize", "pane.resize_right"},
    {"k", "resize", "pane.resize_up"},
    {"j", "resize", "pane.resize_down"},
    {"escape", "resize", "mode.exit"},
    {"q", "resize", "mode.exit"},

    {"k", "scroll", "scroll.up"},
    {"alt+x", "scroll", "command.open"},
    {"ctrl+tab", "scroll", "pane.next"},
    {"ctrl+shift+tab", "scroll", "pane.prev"},
    {"f6", "scroll", "theme.toggle"},
    {"ctrl+shift+b", "scroll", "tabbar.toggle"},
    {"ctrl+shift+j", "scroll", "statusbar.toggle"},
    {"ctrl+shift+n", "scroll", "viewnames.toggle"},
    {"j", "scroll", "scroll.down"},
    {"u", "scroll", "scroll.page_up"},
    {"d", "scroll", "scroll.page_down"},
    {"g", "scroll", "scroll.top"},
    {"shift+g", "scroll", "scroll.bottom"},
    {"escape", "scroll", "mode.exit"},
    {"q", "scroll", "mode.exit"},
};

static void copy_str(char *dst, size_t n, const char *src)
{
    if (!n)
        return;
    snprintf(dst, n, "%s", src ? src : "");
}

static const DtmKeybind k_default_tty_keybinds[] = {
    {"super+return", "normal", "pane.zoom"},
    {"super+shift+return", "normal", "tab.new"},
    {"super+p", "normal", "command.open"},
    {"super+b", "normal", "bars.toggle"},
    {"super+j", "normal", "pane.next"},
    {"super+k", "normal", "pane.prev"},
    {"super+tab", "normal", "tab.prev"},
    {"super+shift+c", "normal", "pane.close"},
    {"super+h", "normal", "pane.resize_left"},
    {"super+l", "normal", "pane.resize_right"},
    {"super+m", "normal", "pane.zoom"},
    {"super+1", "normal", "tab.select:1"},
    {"super+2", "normal", "tab.select:2"},
    {"super+3", "normal", "tab.select:3"},
    {"super+4", "normal", "tab.select:4"},
    {"super+5", "normal", "tab.select:5"},
    {"super+6", "normal", "tab.select:6"},
    {"super+7", "normal", "tab.select:7"},
    {"super+8", "normal", "tab.select:8"},
    {"super+9", "normal", "tab.select:9"},
    {"super+shift+1", "normal", "tab.send:1"},
    {"super+shift+2", "normal", "tab.send:2"},
    {"super+shift+3", "normal", "tab.send:3"},
    {"super+shift+4", "normal", "tab.send:4"},
    {"super+shift+5", "normal", "tab.send:5"},
    {"super+shift+6", "normal", "tab.send:6"},
    {"super+shift+7", "normal", "tab.send:7"},
    {"super+shift+8", "normal", "tab.send:8"},
    {"super+shift+9", "normal", "tab.send:9"},
};

static void keybinds_upsert_arr(DtmKeybind **arr, int *n, const char *mode,
                               const char *key, const char *action)
{
    if (!key[0] || !action[0])
        return;
    for (int i = 0; i < *n; i++) {
        if (strcmp((*arr)[i].mode, mode) == 0 &&
            strcmp((*arr)[i].key, key) == 0) {
            copy_str((*arr)[i].action, sizeof(*arr)[i].action, action);
            return;
        }
    }
    DtmKeybind *p = realloc(*arr, (size_t)(*n + 1) * sizeof *p);
    if (!p)
        return;
    *arr = p;
    DtmKeybind *kb = &(*arr)[(*n)++];
    memset(kb, 0, sizeof *kb);
    copy_str(kb->key, sizeof kb->key, key);
    copy_str(kb->mode, sizeof kb->mode, mode);
    copy_str(kb->action, sizeof kb->action, action);
}

static void keybinds_upsert(DtmConfig *cfg, const char *mode, const char *key,
                            const char *action)
{
    keybinds_upsert_arr(&cfg->keybinds, &cfg->nkeybinds, mode, key, action);
}

void dtm_config_defaults(DtmConfig *cfg)
{
    memset(cfg, 0, sizeof *cfg);

    copy_str(cfg->backend, sizeof cfg->backend, "auto");
    copy_str(cfg->term, sizeof cfg->term, "xterm-256color");
    cfg->scrollback = 10000;
    cfg->greeting = false;
    cfg->greeting_speed = 10.0f;
    copy_str(cfg->greeting_gif, sizeof cfg->greeting_gif,
             "assets/greeting.gif");
    copy_str(cfg->greeting_art, sizeof cfg->greeting_art, "");
    copy_str(cfg->display_device, sizeof cfg->display_device, "auto");
    copy_str(cfg->cef_root, sizeof cfg->cef_root, "");
    cfg->cef_toolbar = true;
    cfg->cef_toolbar_height = 30;
    cfg->cef_popup_panes = true;
    cfg->cef_wheel_reverse = false;
    cfg->cef_wheel_step = 20.0f;
    copy_str(cfg->cef_homepage, sizeof cfg->cef_homepage, "");
    copy_str(cfg->cef_user_agent, sizeof cfg->cef_user_agent, "");
    copy_str(cfg->cef_proxy, sizeof cfg->cef_proxy, "");
    copy_str(cfg->cef_log_severity, sizeof cfg->cef_log_severity, "warning");
    copy_str(cfg->cef_cache_path, sizeof cfg->cef_cache_path, "");
    copy_str(cfg->cef_background, sizeof cfg->cef_background, "#ffffff");
    copy_str(cfg->display_connector, sizeof cfg->display_connector, "auto");
    copy_str(cfg->display_mode, sizeof cfg->display_mode, "preferred");
    cfg->display_scale = 1.0f;

    cfg->width = 1200;
    cfg->height = 760;
    copy_str(cfg->title, sizeof cfg->title, "DTM");
    cfg->decorations = true;
    cfg->opacity = 0.96f;
    cfg->padding = 8;
    cfg->gap = 2;
    cfg->border_width = 2;
    cfg->tab_bar_height = 30;
    cfg->show_tab_bar = true;
    cfg->tab_width = 240;
    cfg->tab_marquee = true;
    cfg->status_bar_height = 24;
    cfg->show_status_bar = true;
    cfg->show_view_names = false;
    cfg->view_name_align = DTM_ALIGN_CENTER;
    cfg->status_animation = true;

    copy_str(cfg->font_family, sizeof cfg->font_family, "DejaVu Sans Mono");
    cfg->font_size = 14;
    cfg->font_weight = 400;
    cfg->line_height = 1.25f;
    copy_str(cfg->ui_font_family, sizeof cfg->ui_font_family, "Noto Sans");
    cfg->ui_font_size = 11;
    cfg->ui_font_weight = 400;
    cfg->ui_font_line_height = 1.35f;

    cfg->bg = dtm_color_hex("#101317e6", DTM_RGB(16, 19, 23));
    cfg->fg = dtm_color_hex("#d8dee9", DTM_RGB(216, 222, 233));
    cfg->cursor = dtm_color_hex("#88c0d0", DTM_RGB(136, 192, 208));
    cfg->selection = dtm_color_hex("#4c566a99", DTM_RGB(76, 86, 106));
    cfg->tabbar_bg = dtm_color_hex("#0b0d10", DTM_RGB(11, 13, 16));
    cfg->border = dtm_color_hex("#2e3440", DTM_RGB(46, 52, 64));
    cfg->border_active = dtm_color_hex("#88c0d0", DTM_RGB(136, 192, 208));

    static const DtmColor nord[16] = {
        {0x3b, 0x42, 0x52, 0xff}, {0xbf, 0x61, 0x6a, 0xff},
        {0xa3, 0xbe, 0x8c, 0xff}, {0xeb, 0xcb, 0x8b, 0xff},
        {0x81, 0xa1, 0xc1, 0xff}, {0xb4, 0x8e, 0xad, 0xff},
        {0x88, 0xc0, 0xd0, 0xff}, {0xe5, 0xe9, 0xf0, 0xff},
        {0x4c, 0x56, 0x6a, 0xff}, {0xbf, 0x61, 0x6a, 0xff},
        {0xa3, 0xbe, 0x8c, 0xff}, {0xeb, 0xcb, 0x8b, 0xff},
        {0x81, 0xa1, 0xc1, 0xff}, {0xb4, 0x8e, 0xad, 0xff},
        {0x8f, 0xbc, 0xbb, 0xff}, {0xec, 0xef, 0xf4, 0xff},
    };
    memcpy(cfg->palette, nord, sizeof nord);

    cfg->glow = 0.45f;
    cfg->glow_radius = 6.0f;
    cfg->blur = true;
    cfg->cursor_blink = true;
    cfg->cursor_smooth = true;
    cfg->cursor_trail = false;
    cfg->cursor_blink_rate = 0.6f;

    copy_str(cfg->theme_dark_path, sizeof cfg->theme_dark_path,
             "themes/vscode-dark-theme.json");
    copy_str(cfg->theme_light_path, sizeof cfg->theme_light_path,
             "themes/vscode-light-theme.json");
    cfg->theme_dark = true;
    cfg->min_contrast = 4.5f;
    dtm_theme_default_dark(&cfg->theme);

    cfg->nkeybinds = DTM_ARRAY_LEN(k_default_keybinds);
    cfg->keybinds = calloc((size_t)cfg->nkeybinds, sizeof *cfg->keybinds);
    if (cfg->keybinds)
        memcpy(cfg->keybinds, k_default_keybinds,
               sizeof k_default_keybinds);
    cfg->ntty_keybinds = DTM_ARRAY_LEN(k_default_tty_keybinds);
    cfg->tty_keybinds =
        calloc((size_t)cfg->ntty_keybinds, sizeof *cfg->tty_keybinds);
    if (cfg->tty_keybinds)
        memcpy(cfg->tty_keybinds, k_default_tty_keybinds,
               sizeof k_default_tty_keybinds);
}

void dtm_config_free(DtmConfig *cfg)
{
    free(cfg->keybinds);
    cfg->keybinds = NULL;
    cfg->nkeybinds = 0;
    free(cfg->tty_keybinds);
    cfg->tty_keybinds = NULL;
    cfg->ntty_keybinds = 0;
}

static const char *js_str(const cJSON *o, const char *k, const char *def)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) && v->valuestring ? v->valuestring : def;
}

static double js_num(const cJSON *o, const char *k, double def)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsNumber(v) ? v->valuedouble : def;
}

static bool js_bool(const cJSON *o, const char *k, bool def)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsBool(v) ? cJSON_IsTrue(v) : def;
}

static int js_align(const cJSON *o, const char *k, int def)
{
    const char *v = js_str(o, k, NULL);
    if (!v)
        return def;
    if (strcasecmp(v, "left") == 0) return DTM_ALIGN_LEFT;
    if (strcasecmp(v, "center") == 0 ||
        strcasecmp(v, "centre") == 0) return DTM_ALIGN_CENTER;
    if (strcasecmp(v, "right") == 0) return DTM_ALIGN_RIGHT;
    return def;
}

static int js_weight(const cJSON *o, const char *k, int def)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    if (cJSON_IsNumber(v))
        return (int)v->valuedouble;
    if (!cJSON_IsString(v) || !v->valuestring)
        return def;
    const char *s = v->valuestring;
    if (strcasecmp(s, "thin") == 0) return 100;
    if (strcasecmp(s, "extralight") == 0 ||
        strcasecmp(s, "extra-light") == 0) return 200;
    if (strcasecmp(s, "light") == 0) return 300;
    if (strcasecmp(s, "regular") == 0 ||
        strcasecmp(s, "normal") == 0) return 400;
    if (strcasecmp(s, "medium") == 0) return 500;
    if (strcasecmp(s, "semibold") == 0 ||
        strcasecmp(s, "semi-bold") == 0 ||
        strcasecmp(s, "demibold") == 0) return 600;
    if (strcasecmp(s, "bold") == 0) return 700;
    if (strcasecmp(s, "extrabold") == 0 ||
        strcasecmp(s, "extra-bold") == 0) return 800;
    if (strcasecmp(s, "black") == 0 ||
        strcasecmp(s, "heavy") == 0) return 900;
    return def;
}

static DtmColor js_color(const cJSON *o, const char *k, DtmColor def)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? dtm_color_hex(v->valuestring, def) : def;
}

static void apply_json(DtmConfig *cfg, const cJSON *root)
{
    const char *s;
    const cJSON *sec;

    if ((s = js_str(root, "backend", NULL)))
        copy_str(cfg->backend, sizeof cfg->backend, s);
    if ((s = js_str(root, "shell", NULL)))
        copy_str(cfg->shell, sizeof cfg->shell, s);
    if ((s = js_str(root, "term", NULL)))
        copy_str(cfg->term, sizeof cfg->term, s);
    cfg->scrollback = (int)js_num(root, "scrollback", cfg->scrollback);
    cfg->greeting = js_bool(root, "greeting", cfg->greeting);
    cfg->greeting_speed =
        (float)js_num(root, "greeting_speed", cfg->greeting_speed);
    if (cfg->greeting_speed < 1.0f)
        cfg->greeting_speed = 1.0f;
    if (cfg->greeting_speed > 60.0f)
        cfg->greeting_speed = 60.0f;
    if ((s = js_str(root, "greeting_gif", NULL)))
        copy_str(cfg->greeting_gif, sizeof cfg->greeting_gif, s);
    if ((s = js_str(root, "greeting_art", NULL)))
        copy_str(cfg->greeting_art, sizeof cfg->greeting_art, s);

    sec = cJSON_GetObjectItemCaseSensitive(root, "cef");
    if (cJSON_IsObject(sec)) {
        if ((s = js_str(sec, "root", NULL)))
            copy_str(cfg->cef_root, sizeof cfg->cef_root, s);
        if ((s = js_str(sec, "library", NULL)))
            copy_str(cfg->cef_library, sizeof cfg->cef_library, s);
        if ((s = js_str(sec, "resources", NULL)))
            copy_str(cfg->cef_resources, sizeof cfg->cef_resources, s);
        cfg->cef_toolbar = js_bool(sec, "toolbar", cfg->cef_toolbar);
        cfg->cef_toolbar_height =
            (int)js_num(sec, "toolbar_height", cfg->cef_toolbar_height);
        if (cfg->cef_toolbar_height < 0)
            cfg->cef_toolbar_height = 0;
        if (cfg->cef_toolbar_height > 120)
            cfg->cef_toolbar_height = 120;
        cfg->cef_popup_panes =
            js_bool(sec, "popup_panes", cfg->cef_popup_panes);
        cfg->cef_wheel_reverse =
            js_bool(sec, "mouse_wheel_reverse", cfg->cef_wheel_reverse);
        cfg->cef_wheel_step = (float)js_num(
            sec, "mouse_wheel_step", (double)cfg->cef_wheel_step);
        if (cfg->cef_wheel_step < 1.0f)
            cfg->cef_wheel_step = 1.0f;
        if (cfg->cef_wheel_step > 200.0f)
            cfg->cef_wheel_step = 200.0f;
        if ((s = js_str(sec, "homepage", NULL)))
            copy_str(cfg->cef_homepage, sizeof cfg->cef_homepage, s);
        if ((s = js_str(sec, "user_agent", NULL)))
            copy_str(cfg->cef_user_agent, sizeof cfg->cef_user_agent, s);
        if ((s = js_str(sec, "proxy", NULL)))
            copy_str(cfg->cef_proxy, sizeof cfg->cef_proxy, s);
        if ((s = js_str(sec, "log_severity", NULL)))
            copy_str(cfg->cef_log_severity, sizeof cfg->cef_log_severity, s);
        if ((s = js_str(sec, "cache_path", NULL)))
            copy_str(cfg->cef_cache_path, sizeof cfg->cef_cache_path, s);
        if ((s = js_str(sec, "background", NULL)))
            copy_str(cfg->cef_background, sizeof cfg->cef_background, s);
    }

    sec = cJSON_GetObjectItemCaseSensitive(root, "display");
    if (cJSON_IsObject(sec)) {
        if ((s = js_str(sec, "device", NULL)))
            copy_str(cfg->display_device, sizeof cfg->display_device, s);
        if ((s = js_str(sec, "connector", NULL)))
            copy_str(cfg->display_connector, sizeof cfg->display_connector, s);
        if ((s = js_str(sec, "mode", NULL)))
            copy_str(cfg->display_mode, sizeof cfg->display_mode, s);
        cfg->display_scale = (float)js_num(sec, "scale", cfg->display_scale);
    }

    sec = cJSON_GetObjectItemCaseSensitive(root, "window");
    if (cJSON_IsObject(sec)) {
        cfg->width = (int)js_num(sec, "width", cfg->width);
        cfg->height = (int)js_num(sec, "height", cfg->height);
        if ((s = js_str(sec, "title", NULL)))
            copy_str(cfg->title, sizeof cfg->title, s);
        cfg->decorations = js_bool(sec, "decorations", cfg->decorations);
        cfg->opacity = (float)js_num(sec, "opacity", cfg->opacity);
        cfg->padding = (int)js_num(sec, "padding", cfg->padding);
        cfg->gap = (int)js_num(sec, "gap", cfg->gap);
        cfg->border_width = (int)js_num(sec, "border_width", cfg->border_width);
        cfg->tab_bar_height = (int)js_num(sec, "tab_bar_height", cfg->tab_bar_height);
        cfg->show_tab_bar = js_bool(sec, "show_tab_bar", cfg->show_tab_bar);
        cfg->tab_width = (int)js_num(sec, "tab_width", cfg->tab_width);
        cfg->tab_marquee = js_bool(sec, "tab_marquee", cfg->tab_marquee);
        cfg->status_bar_height =
            (int)js_num(sec, "status_bar_height", cfg->status_bar_height);
        cfg->show_status_bar =
            js_bool(sec, "show_status_bar", cfg->show_status_bar);
        cfg->show_view_names =
            js_bool(sec, "show_view_names", cfg->show_view_names);
        cfg->view_name_align = (DtmAlign)js_align(
            sec, "view_name_align", cfg->view_name_align);
        cfg->status_animation =
            js_bool(sec, "status_animation", cfg->status_animation);
    }

    sec = cJSON_GetObjectItemCaseSensitive(root, "terminal");
    if (cJSON_IsObject(sec)) {
        const cJSON *font = cJSON_GetObjectItemCaseSensitive(sec, "font");
        if (cJSON_IsObject(font)) {
            if ((s = js_str(font, "family", NULL)))
                copy_str(cfg->font_family, sizeof cfg->font_family, s);
            cfg->font_size = (int)js_num(font, "size", cfg->font_size);
            cfg->font_weight = js_weight(font, "weight", cfg->font_weight);
            cfg->line_height = (float)js_num(font, "line_height",
                                             cfg->line_height);
        }
    }
    sec = cJSON_GetObjectItemCaseSensitive(root, "ui");
    if (cJSON_IsObject(sec)) {
        const cJSON *font = cJSON_GetObjectItemCaseSensitive(sec, "font");
        if (cJSON_IsObject(font)) {
            if ((s = js_str(font, "family", NULL)))
                copy_str(cfg->ui_font_family, sizeof cfg->ui_font_family, s);
            cfg->ui_font_size = (int)js_num(font, "size", cfg->ui_font_size);
            cfg->ui_font_weight =
                js_weight(font, "weight", cfg->ui_font_weight);
            cfg->ui_font_line_height =
                (float)js_num(font, "line_height", cfg->ui_font_line_height);
        }
    }

    sec = cJSON_GetObjectItemCaseSensitive(root, "colors");
    if (cJSON_IsObject(sec)) {
        cfg->bg = js_color(sec, "background", cfg->bg);
        cfg->fg = js_color(sec, "foreground", cfg->fg);
        cfg->cursor = js_color(sec, "cursor", cfg->cursor);
        cfg->selection = js_color(sec, "selection", cfg->selection);
        cfg->tabbar_bg = js_color(sec, "tabbar_background", cfg->tabbar_bg);
        cfg->border = js_color(sec, "border", cfg->border);
        cfg->border_active = js_color(sec, "border_active", cfg->border_active);

        const cJSON *pal = cJSON_GetObjectItemCaseSensitive(sec, "palette");
        if (cJSON_IsArray(pal)) {
            int n = cJSON_GetArraySize(pal);
            for (int i = 0; i < n && i < 16; i++) {
                const cJSON *e = cJSON_GetArrayItem(pal, i);
                if (cJSON_IsString(e))
                    cfg->palette[i] = dtm_color_hex(e->valuestring, cfg->palette[i]);
            }
        }
    }

    sec = cJSON_GetObjectItemCaseSensitive(root, "theme");
    if (cJSON_IsObject(sec)) {
        const char *dark = js_str(sec, "dark", NULL);
        const char *light = js_str(sec, "light", NULL);
        const char *active = js_str(sec, "active", NULL);
        if (dark)
            copy_str(cfg->theme_dark_path, sizeof cfg->theme_dark_path, dark);
        if (light)
            copy_str(cfg->theme_light_path, sizeof cfg->theme_light_path,
                     light);
        if (active)
            cfg->theme_dark = strcasecmp(active, "light") != 0;
        cfg->min_contrast = (float)js_num(sec, "min_contrast",
                                          cfg->min_contrast);
    } else if (cJSON_IsString(sec) && sec->valuestring) {
        cfg->theme_dark = strcasecmp(sec->valuestring, "light") != 0;
    }

    sec = cJSON_GetObjectItemCaseSensitive(root, "effects");
    if (cJSON_IsObject(sec)) {
        cfg->glow = (float)js_num(sec, "glow", cfg->glow);
        cfg->glow_radius = (float)js_num(sec, "glow_radius", cfg->glow_radius);
        cfg->blur = js_bool(sec, "blur", cfg->blur);
        cfg->cursor_blink = js_bool(sec, "cursor_blink", cfg->cursor_blink);
        cfg->cursor_smooth = js_bool(sec, "cursor_smooth", cfg->cursor_smooth);
        cfg->cursor_trail = js_bool(sec, "cursor_trail", cfg->cursor_trail);
        cfg->cursor_blink_rate =
            (float)js_num(sec, "cursor_blink_rate", cfg->cursor_blink_rate);
    }

    sec = cJSON_GetObjectItemCaseSensitive(root, "keybindings");
    if (cJSON_IsArray(sec)) {
        const cJSON *e = NULL;
        cJSON_ArrayForEach(e, sec) {
            if (!cJSON_IsObject(e))
                continue;
            const char *key = js_str(e, "key", NULL);
            const char *action = js_str(e, "action", NULL);
            const char *mode = js_str(e, "mode", "normal");
            if (key && action)
                keybinds_upsert(cfg, mode, key, action);
        }
    }
    sec = cJSON_GetObjectItemCaseSensitive(root, "tty_keybindings");
    if (cJSON_IsArray(sec)) {
        const cJSON *e = NULL;
        cJSON_ArrayForEach(e, sec) {
            if (!cJSON_IsObject(e))
                continue;
            const char *key = js_str(e, "key", NULL);
            const char *action = js_str(e, "action", NULL);
            const char *mode = js_str(e, "mode", "normal");
            if (key && action)
                keybinds_upsert_arr(&cfg->tty_keybinds, &cfg->ntty_keybinds,
                                    mode, key, action);
        }
    }
}

static void clamp_config(DtmConfig *cfg)
{
    cfg->width = dtm_clampi(cfg->width, 320, 16384);
    cfg->height = dtm_clampi(cfg->height, 200, 16384);
    cfg->opacity = dtm_clampf(cfg->opacity, 0.05f, 1.0f);
    cfg->padding = dtm_clampi(cfg->padding, 0, 64);
    cfg->gap = dtm_clampi(cfg->gap, 0, 32);
    cfg->border_width = dtm_clampi(cfg->border_width, 0, 8);
    cfg->tab_bar_height = dtm_clampi(cfg->tab_bar_height, 0, 80);
    cfg->tab_width = dtm_clampi(cfg->tab_width, 120, 480);
    cfg->status_bar_height = dtm_clampi(cfg->status_bar_height, 0, 60);
    cfg->font_size = dtm_clampi(cfg->font_size, 6, 72);
    cfg->font_weight = dtm_clampi(cfg->font_weight, 100, 900);
    cfg->line_height = dtm_clampf(cfg->line_height, 0.8f, 3.0f);
    cfg->ui_font_size = dtm_clampi(cfg->ui_font_size, 6, 48);
    cfg->ui_font_weight = dtm_clampi(cfg->ui_font_weight, 100, 900);
    cfg->ui_font_line_height =
        dtm_clampf(cfg->ui_font_line_height, 0.8f, 3.0f);
    cfg->scrollback = dtm_clampi(cfg->scrollback, 0, 200000);
    cfg->glow = dtm_clampf(cfg->glow, 0.0f, 1.0f);
    cfg->glow_radius = dtm_clampf(cfg->glow_radius, 0.0f, 32.0f);
    cfg->cursor_blink_rate = dtm_clampf(cfg->cursor_blink_rate, 0.05f, 5.0f);
    cfg->min_contrast = dtm_clampf(cfg->min_contrast, 1.0f, 21.0f);
    cfg->display_scale = dtm_clampf(cfg->display_scale, 0.5f, 4.0f);
    cfg->view_name_align = (DtmAlign)dtm_clampi(cfg->view_name_align,
                                               DTM_ALIGN_LEFT, DTM_ALIGN_RIGHT);
}

static char *read_file(const char *path, size_t *out_len)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    long sz = ftell(f);
    if (sz < 0) {
        fclose(f);
        return NULL;
    }
    rewind(f);
    char *buf = malloc((size_t)sz + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[got] = '\0';
    *out_len = got;
    return buf;
}

static void json_error_location(const char *text, const char *pos,
                                int *line, int *col)
{
    *line = 1;
    *col = 1;
    if (!text || !pos || pos < text)
        return;
    for (const char *p = text; p < pos && *p; p++) {
        if (*p == '\n') {
            (*line)++;
            *col = 1;
        } else {
            (*col)++;
        }
    }
}

static bool parse_file(DtmConfig *cfg, const char *path, char *err, size_t errsz)
{
    size_t len = 0;
    char *text = read_file(path, &len);
    if (!text) {
        snprintf(err, errsz, "cannot read %s: %s", path, strerror(errno));
        return false;
    }
    const char *end = NULL;
    cJSON *root = cJSON_ParseWithLengthOpts(text, len, &end, false);
    if (!root) {
        int line, col;
        if (!end)
            end = cJSON_GetErrorPtr();
        json_error_location(text, end, &line, &col);
        snprintf(err, errsz, "%s:%d:%d: invalid JSON near this point",
                 path, line, col);
        free(text);
        return false;
    }
    if (!cJSON_IsObject(root)) {
        snprintf(err, errsz, "%s:1:1: config root must be a JSON object", path);
        cJSON_Delete(root);
        free(text);
        return false;
    }

    apply_json(cfg, root);
    cJSON_Delete(root);
    free(text);
    clamp_config(cfg);

    copy_str(cfg->source_path, sizeof cfg->source_path, path);
    struct stat st;
    if (stat(path, &st) == 0) {
        cfg->source_mtime = (uint64_t)st.st_mtime;
        cfg->source_mtime_ns = (uint64_t)st.st_mtim.tv_nsec;
    }
    return true;
}

static bool find_default_path(char *buf, size_t n)
{
    const char *env;
    struct stat st;

    env = getenv("DTM_CONFIG");
    if (env && *env && stat(env, &st) == 0) {
        copy_str(buf, n, env);
        return true;
    }
    env = getenv("XDG_CONFIG_HOME");
    if (env && *env) {
        snprintf(buf, n, "%s/dtm/dtm.json", env);
        if (stat(buf, &st) == 0)
            return true;
    }
    env = getenv("HOME");
    if (env && *env) {
        snprintf(buf, n, "%s/.config/dtm/dtm.json", env);
        if (stat(buf, &st) == 0)
            return true;
    }
    copy_str(buf, n, "configs/dtm.json");
    if (stat(buf, &st) == 0)
        return true;
    copy_str(buf, n, "/etc/dtm/dtm.json");
    if (stat(buf, &st) == 0)
        return true;
    return false;
}

bool dtm_config_load(DtmConfig *cfg, const char *path, char *err, size_t errsz)
{
    if (err && errsz)
        err[0] = '\0';

    dtm_config_defaults(cfg);

    char resolved[PATH_MAX];
    const char *use = path;
    bool explicit_path = path != NULL;
    if (!use) {
        if (!find_default_path(resolved, sizeof resolved)) {
            if (err && errsz)
                snprintf(err, errsz, "no config found, using built-in defaults");
            return true;
        }
        use = resolved;
    }

    DtmConfig tmp;
    dtm_config_defaults(&tmp);
    if (!parse_file(&tmp, use, err, errsz)) {
        dtm_config_free(&tmp);
        if (!explicit_path) {
            /* Explicit paths are an error, implicit misses are just warnings. */
            if (err && errsz)
                snprintf(err, errsz, "failed to parse %s, using defaults", use);
            return true;
        }
        return false;
    }

    dtm_config_free(cfg);
    *cfg = tmp;
    return true;
}

bool dtm_config_reload(DtmConfig *cfg, char *err, size_t errsz)
{
    if (err && errsz)
        err[0] = '\0';
    if (!cfg->source_path[0])
        return false;

    DtmConfig tmp;
    dtm_config_defaults(&tmp);
    if (!parse_file(&tmp, cfg->source_path, err, errsz)) {
        dtm_config_free(&tmp);
        return false;
    }

    dtm_config_free(cfg);
    *cfg = tmp;
    return true;
}

bool dtm_config_changed(const DtmConfig *cfg)
{
    struct stat st;
    if (!cfg->source_path[0])
        return false;
    if (stat(cfg->source_path, &st) != 0)
        return false;
    return (uint64_t)st.st_mtime != cfg->source_mtime ||
           (uint64_t)st.st_mtim.tv_nsec != cfg->source_mtime_ns;
}

void dtm_config_reset_fallback(DtmConfig *cfg)
{
    char path[sizeof cfg->source_path];
    copy_str(path, sizeof path, cfg->source_path);
    dtm_config_free(cfg);
    dtm_config_defaults(cfg);
    copy_str(cfg->source_path, sizeof cfg->source_path, path);
    struct stat st;
    if (path[0] && stat(path, &st) == 0) {
        cfg->source_mtime = (uint64_t)st.st_mtime;
        cfg->source_mtime_ns = (uint64_t)st.st_mtim.tv_nsec;
    }
}

static char *json_indent_two_spaces(const char *text)
{
    size_t cap = strlen(text) * 2 + 1;
    char *out = malloc(cap);
    if (!out)
        return NULL;
    size_t o = 0;
    const char *p = text;
    while (*p) {
        const char *eol = strchr(p, '\n');
        size_t n = eol ? (size_t)(eol - p) : strlen(p);
        size_t tabs = 0;
        while (tabs < n && p[tabs] == '\t')
            tabs++;
        for (size_t i = 0; i < tabs * 2 && o + 1 < cap; i++)
            out[o++] = ' ';
        for (size_t i = tabs; i < n && o + 1 < cap; i++)
            out[o++] = p[i] == '\t' ? ' ' : p[i];
        if (eol && o + 1 < cap)
            out[o++] = '\n';
        p += n + (eol ? 1 : 0);
    }
    out[o] = '\0';
    return out;
}

bool dtm_config_save_ui(DtmConfig *cfg, char *err, size_t errsz)
{
    if (err && errsz)
        err[0] = '\0';
    if (!cfg->source_path[0]) {
        snprintf(err, errsz, "no config file to save");
        return false;
    }

    size_t len = 0;
    char *text = read_file(cfg->source_path, &len);
    if (!text) {
        snprintf(err, errsz, "cannot read %s: %s", cfg->source_path,
                 strerror(errno));
        return false;
    }
    const char *end = NULL;
    cJSON *root = cJSON_ParseWithLengthOpts(text, len, &end, false);
    if (!root) {
        int line, col;
        if (!end)
            end = cJSON_GetErrorPtr();
        json_error_location(text, end, &line, &col);
        snprintf(err, errsz, "%s:%d:%d: cannot save invalid JSON",
                 cfg->source_path, line, col);
        free(text);
        return false;
    }
    if (!cJSON_IsObject(root)) {
        snprintf(err, errsz, "%s: config root must be a JSON object",
                 cfg->source_path);
        cJSON_Delete(root);
        free(text);
        return false;
    }

    cJSON *win = cJSON_GetObjectItemCaseSensitive(root, "window");
    if (!cJSON_IsObject(win)) {
        cJSON_DeleteItemFromObject(root, "window");
        win = cJSON_CreateObject();
        if (!win) {
            snprintf(err, errsz, "out of memory");
            cJSON_Delete(root);
            free(text);
            return false;
        }
        cJSON_AddItemToObject(root, "window", win);
    }
    cJSON_DeleteItemFromObject(win, "show_tab_bar");
    cJSON_DeleteItemFromObject(win, "show_status_bar");
    cJSON_DeleteItemFromObject(win, "show_view_names");
    cJSON_AddBoolToObject(win, "show_tab_bar", cfg->show_tab_bar);
    cJSON_AddBoolToObject(win, "show_status_bar", cfg->show_status_bar);
    cJSON_AddBoolToObject(win, "show_view_names", cfg->show_view_names);
    cJSON_DeleteItemFromObject(win, "view_name_align");
    cJSON_AddStringToObject(win, "view_name_align",
                            cfg->view_name_align == DTM_ALIGN_LEFT ? "left" :
                            cfg->view_name_align == DTM_ALIGN_RIGHT ? "right" :
                            "center");

    cJSON *theme = cJSON_GetObjectItemCaseSensitive(root, "theme");
    if (!cJSON_IsObject(theme)) {
        cJSON_DeleteItemFromObject(root, "theme");
        theme = cJSON_CreateObject();
        if (!theme) {
            snprintf(err, errsz, "out of memory");
            cJSON_Delete(root);
            free(text);
            return false;
        }
        cJSON_AddItemToObject(root, "theme", theme);
    }
    cJSON_DeleteItemFromObject(theme, "active");
    cJSON_AddStringToObject(theme, "active",
                            cfg->theme_dark ? "dark" : "light");

    char *printed = cJSON_Print(root);
    cJSON_Delete(root);
    free(text);
    if (!printed) {
        snprintf(err, errsz, "cannot serialize config");
        return false;
    }
    char *pretty = json_indent_two_spaces(printed);
    free(printed);
    if (!pretty) {
        snprintf(err, errsz, "out of memory");
        return false;
    }

    char tmp[PATH_MAX + 64];
    snprintf(tmp, sizeof tmp, "%s.tmp.%ld", cfg->source_path,
             (long)getpid());
    FILE *f = fopen(tmp, "wb");
    if (!f) {
        snprintf(err, errsz, "cannot write %s: %s", tmp, strerror(errno));
        free(pretty);
        return false;
    }
    size_t plen = strlen(pretty);
    bool ok = fwrite(pretty, 1, plen, f) == plen;
    if (ok)
        ok = fputc('\n', f) != EOF;
    if (ok)
        ok = fflush(f) == 0;
    if (ok)
        ok = fsync(fileno(f)) == 0;
    if (fclose(f) != 0)
        ok = false;
    free(pretty);
    if (!ok) {
        snprintf(err, errsz, "cannot write %s: %s", tmp, strerror(errno));
        unlink(tmp);
        return false;
    }
    if (rename(tmp, cfg->source_path) != 0) {
        snprintf(err, errsz, "cannot replace %s: %s", cfg->source_path,
                 strerror(errno));
        unlink(tmp);
        return false;
    }

    struct stat st;
    if (stat(cfg->source_path, &st) == 0) {
        cfg->source_mtime = (uint64_t)st.st_mtime;
        cfg->source_mtime_ns = (uint64_t)st.st_mtim.tv_nsec;
    }
    return true;
}

void dtm_config_print(const DtmConfig *cfg)
{
    DTM_LOG("config: %s", cfg->source_path[0] ? cfg->source_path : "(defaults)");
    DTM_LOG("backend=%s term=%s size=%dx%d opacity=%.2f scrollback=%d",
           cfg->backend, cfg->term, cfg->width, cfg->height,
           cfg->opacity, cfg->scrollback);
    DTM_LOG("display: device=%s connector=%s mode=%s scale=%.2f",
           cfg->display_device, cfg->display_connector, cfg->display_mode,
           cfg->display_scale);
    DTM_LOG("font=%s %dpt weight=%d line=%.2f padding=%d gap=%d border=%d tabbar=%d tabw=%d",
           cfg->font_family, cfg->font_size, cfg->font_weight,
           cfg->line_height, cfg->padding, cfg->gap, cfg->border_width,
           cfg->tab_bar_height, cfg->tab_width);
    DTM_LOG("bars: tabs=%s status=%s names=%s",
           cfg->show_tab_bar ? "shown" : "hidden",
           cfg->show_status_bar ? "shown" : "hidden",
           cfg->show_view_names ? "shown" : "hidden");
    DTM_LOG("view names: align=%s", cfg->view_name_align == DTM_ALIGN_LEFT
           ? "left" : cfg->view_name_align == DTM_ALIGN_RIGHT ? "right"
           : "center");
    DTM_LOG("ui_font=%s %dpt weight=%d line=%.2f", cfg->ui_font_family,
           cfg->ui_font_size, cfg->ui_font_weight,
           cfg->ui_font_line_height);
    DTM_LOG("effects: glow=%.2f radius=%.1f blur=%d blink=%d smooth=%d trail=%d",
           cfg->glow, cfg->glow_radius, cfg->blur, cfg->cursor_blink,
           cfg->cursor_smooth, cfg->cursor_trail);
    DTM_LOG("theme: %s (dark=%s light=%s) min_contrast=%.1f",
           cfg->theme_dark ? "dark" : "light", cfg->theme_dark_path,
           cfg->theme_light_path, cfg->min_contrast);
    DTM_LOG("keybindings: %d", cfg->nkeybinds);
}

DtmColor dtm_config_palette_color(const DtmConfig *cfg, int idx)
{
    if (idx < 0)
        idx = 0;
    if (idx < 16)
        return cfg->palette[idx];
    if (idx < 232) {
        static const int v[6] = {0, 95, 135, 175, 215, 255};
        int i = idx - 16;
        return DTM_RGB(v[i / 36], v[(i / 6) % 6], v[i % 6]);
    }
    int g = 8 + (idx - 232) * 10;
    if (g > 255)
        g = 255;
    return DTM_RGB(g, g, g);
}

DtmColor dtm_config_resolve_color(const DtmConfig *cfg, uint32_t color,
                                DtmColor def)
{
    if (color == DTM_COLOR_DEFAULT)
        return def;
    if (DTM_COLOR_IS_INDEX(color))
        return dtm_config_palette_color(cfg, (int)DTM_COLOR_INDEX_OF(color));
    return DTM_RGB(DTM_COLOR_R_OF(color), DTM_COLOR_G_OF(color),
                  DTM_COLOR_B_OF(color));
}

static float color_luminance(DtmColor c)
{
    float ch[3] = {(float)c.r / 255.0f, (float)c.g / 255.0f,
                   (float)c.b / 255.0f};
    for (int i = 0; i < 3; i++)
        ch[i] = ch[i] <= 0.03928f ? ch[i] / 12.92f
                                  : powf((ch[i] + 0.055f) / 1.055f, 2.4f);
    return 0.2126f * ch[0] + 0.7152f * ch[1] + 0.0722f * ch[2];
}

static float color_contrast(DtmColor a, DtmColor b)
{
    float la = color_luminance(a);
    float lb = color_luminance(b);
    float hi = fmaxf(la, lb);
    float lo = fminf(la, lb);
    return (hi + 0.05f) / (lo + 0.05f);
}

static DtmColor contrast_fix(DtmColor fg, DtmColor bg, float target)
{
    if (target <= 1.0f || color_contrast(fg, bg) >= target)
        return fg;
    bool light_bg = color_luminance(bg) > 0.5f;
    int lo = 0, hi = 1000;
    for (int i = 0; i < 20; i++) {
        int mid = (lo + hi) / 2;
        float t = (float)mid / 1000.0f;
        DtmColor c = fg;
        if (light_bg) {
            c.r = (uint8_t)lroundf((float)fg.r * (1.0f - t));
            c.g = (uint8_t)lroundf((float)fg.g * (1.0f - t));
            c.b = (uint8_t)lroundf((float)fg.b * (1.0f - t));
        } else {
            c.r = (uint8_t)lroundf((float)fg.r + (255.0f - fg.r) * t);
            c.g = (uint8_t)lroundf((float)fg.g + (255.0f - fg.g) * t);
            c.b = (uint8_t)lroundf((float)fg.b + (255.0f - fg.b) * t);
        }
        if (color_contrast(c, bg) >= target)
            hi = mid;
        else
            lo = mid + 1;
    }
    float t = (float)hi / 1000.0f;
    DtmColor c = fg;
    if (light_bg) {
        c.r = (uint8_t)lroundf((float)fg.r * (1.0f - t));
        c.g = (uint8_t)lroundf((float)fg.g * (1.0f - t));
        c.b = (uint8_t)lroundf((float)fg.b * (1.0f - t));
    } else {
        c.r = (uint8_t)lroundf((float)fg.r + (255.0f - fg.r) * t);
        c.g = (uint8_t)lroundf((float)fg.g + (255.0f - fg.g) * t);
        c.b = (uint8_t)lroundf((float)fg.b + (255.0f - fg.b) * t);
    }
    return c;
}

void dtm_config_apply_theme(DtmConfig *cfg, const DtmTheme *theme, bool dark)
{
    if (!cfg || !theme)
        return;
    uint8_t bg_a = cfg->bg.a;
    cfg->theme = *theme;
    cfg->theme_dark = dark;
    cfg->bg = theme->bg;
    cfg->bg.a = bg_a;
    cfg->fg = theme->fg;
    cfg->cursor = theme->cursor;
    cfg->selection = theme->selection;
    memcpy(cfg->palette, theme->palette, sizeof cfg->palette);
    cfg->tabbar_bg = theme->tabbar_bg;
    cfg->border = theme->border;
    cfg->border_active = theme->border_active;

    if (!dark) {
        DtmColor bg = cfg->bg;
        bg.a = 255;
        cfg->fg = contrast_fix(cfg->fg, bg, cfg->min_contrast);
        for (int i = 0; i < 16; i++)
            cfg->palette[i] = contrast_fix(cfg->palette[i], bg,
                                           cfg->min_contrast);
    }
}
