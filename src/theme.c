#include "cterm/theme.h"

#include <cjson/cJSON.h>

static const char *k_ansi_keys[16] = {
    "terminal.ansiBlack", "terminal.ansiRed", "terminal.ansiGreen",
    "terminal.ansiYellow", "terminal.ansiBlue", "terminal.ansiMagenta",
    "terminal.ansiCyan", "terminal.ansiWhite", "terminal.ansiBrightBlack",
    "terminal.ansiBrightRed", "terminal.ansiBrightGreen",
    "terminal.ansiBrightYellow", "terminal.ansiBrightBlue",
    "terminal.ansiBrightMagenta", "terminal.ansiBrightCyan",
    "terminal.ansiBrightWhite",
};

void ct_theme_default_dark(CtTheme *t)
{
    memset(t, 0, sizeof *t);
    t->is_light = false;
    t->bg = ct_color_hex("#1e1e1e", CT_RGB(30, 30, 30));
    t->fg = ct_color_hex("#d4d4d4", CT_RGB(212, 212, 212));
    t->cursor = ct_color_hex("#aeafad", CT_RGB(174, 175, 173));
    t->selection = ct_color_hex("#264f78", CT_RGB(38, 79, 120));
    static const char *const pal[16] = {
        "#000000", "#cd3131", "#0dbc79", "#e5e510", "#2472c8", "#bc3fbc",
        "#11a8cd", "#e5e5e5", "#666666", "#f14c4c", "#23d18b", "#f5f543",
        "#3b8eea", "#d670d6", "#29b8db", "#e5e5e5",
    };
    for (int i = 0; i < 16; i++)
        t->palette[i] = ct_color_hex(pal[i], CT_RGB(204, 204, 204));
    t->tabbar_bg = ct_color_hex("#252526", CT_RGB(37, 37, 38));
    t->tab_active_bg = ct_color_hex("#1e1e1e", CT_RGB(30, 30, 30));
    t->tab_inactive_bg = ct_color_hex("#2d2d2d", CT_RGB(45, 45, 45));
    t->tab_active_fg = ct_color_hex("#ffffff", CT_RGB(255, 255, 255));
    t->tab_inactive_fg = ct_color_hex("#969696", CT_RGB(150, 150, 150));
    t->tab_border = ct_color_hex("#252526", CT_RGB(37, 37, 38));
    t->tab_active_border = ct_color_hex("#007acc", CT_RGB(0, 122, 204));
    t->border = ct_color_hex("#3c3c3c", CT_RGB(60, 60, 60));
    t->border_active = ct_color_hex("#007fd4", CT_RGB(0, 127, 212));
    t->quick_bg = ct_color_hex("#252526", CT_RGB(37, 37, 38));
    t->quick_fg = ct_color_hex("#cccccc", CT_RGB(204, 204, 204));
    t->quick_muted = ct_color_hex("#858585", CT_RGB(133, 133, 133));
    t->quick_border = ct_color_hex("#454545", CT_RGB(69, 69, 69));
    t->quick_input_bg = ct_color_hex("#3c3c3c", CT_RGB(60, 60, 60));
    t->quick_input_fg = ct_color_hex("#cccccc", CT_RGB(204, 204, 204));
    t->quick_input_border = ct_color_hex("#007fd4", CT_RGB(0, 127, 212));
    t->quick_sel_bg = ct_color_hex("#04395e", CT_RGB(4, 57, 94));
    t->quick_sel_fg = ct_color_hex("#ffffff", CT_RGB(255, 255, 255));
    t->quick_match = ct_color_hex("#4daafc", CT_RGB(77, 170, 252));
    t->quick_match_sel = ct_color_hex("#ffffff", CT_RGB(255, 255, 255));
    t->shadow = CT_RGBA(0, 0, 0, 112);
    t->status_bg = ct_color_hex("#191a1b", CT_RGB(25, 26, 27));
    t->status_fg = ct_color_hex("#8c8c8c", CT_RGB(140, 140, 140));
    t->status_accent = ct_color_hex("#307e9f", CT_RGB(48, 126, 159));
    t->status_border = ct_color_hex("#2a2b2c", CT_RGB(42, 43, 44));
}

void ct_theme_default_light(CtTheme *t)
{
    memset(t, 0, sizeof *t);
    t->is_light = true;
    t->bg = ct_color_hex("#ffffff", CT_RGB(255, 255, 255));
    t->fg = ct_color_hex("#333333", CT_RGB(51, 51, 51));
    t->cursor = ct_color_hex("#000000", CT_RGB(0, 0, 0));
    t->selection = ct_color_hex("#add6ff", CT_RGB(173, 214, 255));
    static const char *const pal[16] = {
        "#000000", "#cd3131", "#00bc00", "#949800", "#0451a5", "#bc05bc",
        "#0598bc", "#555555", "#666666", "#cd3131", "#14ce14", "#b5ba00",
        "#0451a5", "#bc05bc", "#0598bc", "#a5a5a5",
    };
    for (int i = 0; i < 16; i++)
        t->palette[i] = ct_color_hex(pal[i], CT_RGB(51, 51, 51));
    t->tabbar_bg = ct_color_hex("#f3f3f3", CT_RGB(243, 243, 243));
    t->tab_active_bg = ct_color_hex("#ffffff", CT_RGB(255, 255, 255));
    t->tab_inactive_bg = ct_color_hex("#ececec", CT_RGB(236, 236, 236));
    t->tab_active_fg = ct_color_hex("#333333", CT_RGB(51, 51, 51));
    t->tab_inactive_fg = ct_color_hex("#8f8f8f", CT_RGB(143, 143, 143));
    t->tab_border = ct_color_hex("#e7e7e7", CT_RGB(231, 231, 231));
    t->tab_active_border = ct_color_hex("#0090f1", CT_RGB(0, 144, 241));
    t->border = ct_color_hex("#e7e7e7", CT_RGB(231, 231, 231));
    t->border_active = ct_color_hex("#0090f1", CT_RGB(0, 144, 241));
    t->quick_bg = ct_color_hex("#f3f3f3", CT_RGB(243, 243, 243));
    t->quick_fg = ct_color_hex("#333333", CT_RGB(51, 51, 51));
    t->quick_muted = ct_color_hex("#6e6e6e", CT_RGB(110, 110, 110));
    t->quick_border = ct_color_hex("#e7e7e7", CT_RGB(231, 231, 231));
    t->quick_input_bg = ct_color_hex("#ffffff", CT_RGB(255, 255, 255));
    t->quick_input_fg = ct_color_hex("#333333", CT_RGB(51, 51, 51));
    t->quick_input_border = ct_color_hex("#0090f1", CT_RGB(0, 144, 241));
    t->quick_sel_bg = ct_color_hex("#0060c0", CT_RGB(0, 96, 192));
    t->quick_sel_fg = ct_color_hex("#ffffff", CT_RGB(255, 255, 255));
    t->quick_match = ct_color_hex("#0066bf", CT_RGB(0, 102, 191));
    t->quick_match_sel = ct_color_hex("#ffffff", CT_RGB(255, 255, 255));
    t->shadow = CT_RGBA(0, 0, 0, 64);
    t->status_bg = ct_color_hex("#fafafd", CT_RGB(250, 250, 253));
    t->status_fg = ct_color_hex("#606060", CT_RGB(96, 96, 96));
    t->status_accent = ct_color_hex("#0069cc", CT_RGB(0, 105, 204));
    t->status_border = ct_color_hex("#f0f1f2", CT_RGB(240, 241, 242));
}

static CtColor theme_color(const cJSON *colors, const char *key, CtColor def)
{
    if (!colors)
        return def;
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(colors, key);
    return cJSON_IsString(v) ? ct_color_hex(v->valuestring, def) : def;
}

static void apply_colors(CtTheme *t, const cJSON *colors)
{
    if (!colors)
        return;
    t->bg = theme_color(colors, "terminal.background",
                        theme_color(colors, "editor.background", t->bg));
    t->fg = theme_color(colors, "terminal.foreground",
                        theme_color(colors, "editor.foreground", t->fg));
    t->cursor = theme_color(
        colors, "terminalCursor.foreground",
        theme_color(colors, "editorCursor.foreground", t->cursor));
    t->selection = theme_color(
        colors, "terminal.selectionBackground",
        theme_color(colors, "editor.selectionBackground", t->selection));

    t->tabbar_bg = theme_color(
        colors, "editorGroupHeader.tabsBackground",
        theme_color(colors, "sideBar.background", t->tabbar_bg));
    t->tab_active_bg =
        theme_color(colors, "tab.activeBackground", t->tab_active_bg);
    t->tab_inactive_bg =
        theme_color(colors, "tab.inactiveBackground", t->tab_inactive_bg);
    t->tab_active_fg =
        theme_color(colors, "tab.activeForeground", t->tab_active_fg);
    t->tab_inactive_fg =
        theme_color(colors, "tab.inactiveForeground", t->tab_inactive_fg);
    t->tab_border = theme_color(
        colors, "tab.border",
        theme_color(colors, "editorGroupHeader.tabsBorder", t->tab_border));
    t->tab_active_border = theme_color(
        colors, "tab.activeBorderTop",
        theme_color(colors, "focusBorder", t->tab_active_border));

    t->border = theme_color(
        colors, "panel.border",
        theme_color(colors, "editorWidget.border", t->border));
    t->border_active = theme_color(
        colors, "focusBorder",
        theme_color(colors, "tab.activeBorderTop", t->border_active));

    t->quick_bg = theme_color(
        colors, "quickInput.background",
        theme_color(colors, "editorWidget.background", t->quick_bg));
    t->quick_fg = theme_color(
        colors, "quickInput.foreground",
        theme_color(colors, "editorWidget.foreground", t->quick_fg));
    t->quick_muted = theme_color(
        colors, "descriptionForeground",
        theme_color(colors, "disabledForeground", t->quick_muted));
    t->quick_border = theme_color(
        colors, "editorWidget.border",
        theme_color(colors, "quickInput.border", t->quick_border));
    t->quick_input_bg =
        theme_color(colors, "input.background", t->quick_input_bg);
    t->quick_input_fg =
        theme_color(colors, "input.foreground", t->quick_input_fg);
    t->quick_input_border = theme_color(
        colors, "focusBorder",
        theme_color(colors, "input.border", t->quick_input_border));
    t->quick_sel_bg = theme_color(
        colors, "quickInputList.focusBackground",
        theme_color(colors, "list.activeSelectionBackground", t->quick_sel_bg));
    t->quick_sel_fg = theme_color(
        colors, "quickInputList.focusForeground",
        theme_color(colors, "list.activeSelectionForeground", t->quick_sel_fg));
    t->quick_match = theme_color(
        colors, "list.highlightForeground",
        theme_color(colors, "quickInputList.focusHighlightForeground",
                    t->quick_match));
    t->quick_match_sel = theme_color(
        colors, "quickInputList.focusHighlightForeground", t->quick_match_sel);

    CtColor sh = theme_color(colors, "widget.shadow", t->shadow);
    if (sh.a > 0)
        t->shadow = sh;

    t->status_bg =
        theme_color(colors, "statusBar.background", t->status_bg);
    t->status_fg =
        theme_color(colors, "statusBar.foreground", t->status_fg);
    t->status_border =
        theme_color(colors, "statusBar.border", t->status_border);
    t->status_accent = theme_color(
        colors, "badge.background",
        theme_color(colors, "focusBorder", t->status_accent));

    for (int i = 0; i < 16; i++)
        t->palette[i] = theme_color(colors, k_ansi_keys[i], t->palette[i]);
}

static char *read_file(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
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
    *len = got;
    return buf;
}

static void join_path(char *out, size_t cap, const char *base, const char *rel)
{
    if (!rel) {
        out[0] = '\0';
        return;
    }
    if (rel[0] == '/' || !base) {
        snprintf(out, cap, "%s", rel);
        return;
    }
    const char *slash = strrchr(base, '/');
    if (!slash) {
        snprintf(out, cap, "%s", rel);
        return;
    }
    snprintf(out, cap, "%.*s/%s", (int)(slash - base), base, rel);
}

static bool load_file(const char *path, bool fallback_light, CtTheme *t,
                      int depth, char *err, size_t errsz)
{
    if (depth > 8) {
        snprintf(err, errsz, "theme include depth exceeded");
        return false;
    }
    size_t len = 0;
    char *text = read_file(path, &len);
    if (!text) {
        snprintf(err, errsz, "cannot read theme %s", path);
        return false;
    }
    cJSON *root = cJSON_ParseWithLength(text, len);
    free(text);
    if (!root || !cJSON_IsObject(root)) {
        snprintf(err, errsz, "invalid theme JSON %s", path);
        cJSON_Delete(root);
        return false;
    }

    const cJSON *type = cJSON_GetObjectItemCaseSensitive(root, "type");
    bool have_type = false;
    bool type_light = false;
    if (cJSON_IsString(type)) {
        have_type = true;
        type_light = strcmp(type->valuestring, "light") == 0;
    }

    const cJSON *inc = cJSON_GetObjectItemCaseSensitive(root, "include");
    if (cJSON_IsString(inc) && inc->valuestring && *inc->valuestring) {
        char inc_path[1024];
        join_path(inc_path, sizeof inc_path, path, inc->valuestring);
        char inc_err[256] = {0};
        if (!load_file(inc_path, fallback_light, t, depth + 1, inc_err,
                       sizeof inc_err))
            CT_WARN("theme include failed: %s", inc_err);
    }

    if (have_type)
        t->is_light = type_light;
    else if (depth == 0)
        t->is_light = fallback_light;

    const cJSON *colors = cJSON_GetObjectItemCaseSensitive(root, "colors");
    if (cJSON_IsObject(colors))
        apply_colors(t, colors);
    else
        apply_colors(t, root);

    cJSON_Delete(root);
    return true;
}

bool ct_theme_load_vscode(const char *path, bool fallback_light, CtTheme *t,
                          char *err, size_t errsz)
{
    if (!t)
        return false;
    if (fallback_light)
        ct_theme_default_light(t);
    else
        ct_theme_default_dark(t);
    if (err && errsz)
        err[0] = '\0';
    if (!path || !*path) {
        snprintf(err, errsz, "empty theme path");
        return false;
    }
    return load_file(path, fallback_light, t, 0, err, errsz);
}
