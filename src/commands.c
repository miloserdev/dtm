#include "dtm/commands.h"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "args.h"
#pragma GCC diagnostic pop

#include <ctype.h>
#include <fcntl.h>
#include <stdarg.h>
#include <unistd.h>

#define CMD_ACTION_MAX 512
#define CMD_CAPTURE_MAX 8192

static args_command_t tab_table[];
static args_command_t pane_table[];
static args_command_t root_table[];

static DtmCommandHost *host_of(args_context_t *ctx)
{
    return ctx->data;
}

static void out_fmt(args_context_t *ctx, const char *fmt, ...)
{
    DtmCommandHost *h = host_of(ctx);
    if (!h || !h->output)
        return;
    char buf[CMD_ACTION_MAX];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    h->output(h->user, buf);
}

static int apply(args_context_t *ctx, const char *action)
{
    DtmCommandHost *h = host_of(ctx);
    if (h && h->apply)
        h->apply(h->user, action);
    return 0;
}

static const char *arg1(args_context_t *ctx)
{
    if (ctx->idx >= ctx->av->count)
        return "";
    return ctx->av->tokens[ctx->idx];
}

static const char *match_word(const char *tok, const char *const *words, int n)
{
    int idx = args_find_name(tok, words, sizeof *words, 0, (size_t)n);
    return idx >= 0 ? words[idx] : NULL;
}

static int h_tab_new(args_context_t *ctx)
{
    return apply(ctx, "tab.new");
}

static int h_tab_close(args_context_t *ctx)
{
    return apply(ctx, "tab.close");
}

static int h_tab_next(args_context_t *ctx)
{
    return apply(ctx, "tab.next");
}

static int h_tab_prev(args_context_t *ctx)
{
    return apply(ctx, "tab.prev");
}

static int h_tab_send(args_context_t *ctx)
{
    const char *idx = arg1(ctx);
    if (!*idx) {
        out_fmt(ctx, "usage: tab send <1-99>");
        return 0;
    }
    char action[64];
    snprintf(action, sizeof action, "tab.send:%d", atoi(idx));
    return apply(ctx, action);
}

static int h_tab_select(args_context_t *ctx)
{
    unsigned long n = 0;
    if (args_parse_uint(arg1(ctx), 1, 99, &n) != 0) {
        out_fmt(ctx, "usage: tab select <1-99>");
        return 0;
    }
    char action[64];
    snprintf(action, sizeof action, "tab.select:%lu", n);
    return apply(ctx, action);
}

static int h_view_rename(args_context_t *ctx)
{
    char action[CMD_ACTION_MAX];
    int n = snprintf(action, sizeof action, "view.rename@");
    for (int i = ctx->idx; i < ctx->av->count; i++) {
        const char *tok = ctx->av->tokens[i];
        if (!tok || !*tok)
            continue;
        if (n > (int)strlen("view.rename@") &&
            n < (int)sizeof action - 1)
            action[n++] = ' ';
        int need = (int)strlen(tok);
        if (n + need >= (int)sizeof action)
            need = (int)sizeof action - n - 1;
        if (need <= 0)
            break;
        memcpy(action + n, tok, (size_t)need);
        n += need;
        action[n] = '\0';
    }
    if (n <= (int)strlen("view.rename@")) {
        out_fmt(ctx, "usage: view rename <name>");
        return 0;
    }
    return apply(ctx, action);
}

static int h_view_autoname(args_context_t *ctx)
{
    return apply(ctx, "view.autoname");
}

static int h_pane_split_horizontal(args_context_t *ctx)
{
    return apply(ctx, "pane.split_horizontal");
}

static int h_pane_split_vertical(args_context_t *ctx)
{
    return apply(ctx, "pane.split_vertical");
}

static int h_pane_split_image(args_context_t *ctx)
{
    const char *path = arg1(ctx);
    if (!*path) {
        out_fmt(ctx, "usage: pane split-image <path.png>");
        return 0;
    }
    char action[CMD_ACTION_MAX];
    snprintf(action, sizeof action, "pane.split_horizontal@image:%s", path);
    return apply(ctx, action);
}

static int h_pane_close(args_context_t *ctx)
{
    return apply(ctx, "pane.close");
}

static int h_pane_zoom(args_context_t *ctx)
{
    return apply(ctx, "pane.zoom");
}

static int h_pane_next(args_context_t *ctx)
{
    return apply(ctx, "pane.next");
}

static int h_pane_prev(args_context_t *ctx)
{
    return apply(ctx, "pane.prev");
}

static int h_pane_focus(args_context_t *ctx)
{
    static const char *const dirs[] = {"left", "right", "up", "down"};
    const char *d = match_word(arg1(ctx), dirs, 4);
    if (!d) {
        out_fmt(ctx, "usage: pane focus left|right|up|down");
        return 0;
    }
    char action[64];
    snprintf(action, sizeof action, "pane.focus_%s", d);
    return apply(ctx, action);
}

static int h_pane_resize(args_context_t *ctx)
{
    static const char *const dirs[] = {"left", "right", "up", "down"};
    const char *d = match_word(arg1(ctx), dirs, 4);
    if (!d) {
        out_fmt(ctx, "usage: pane resize left|right|up|down");
        return 0;
    }
    char action[64];
    snprintf(action, sizeof action, "pane.resize_%s", d);
    return apply(ctx, action);
}

static int h_mode(args_context_t *ctx)
{
    static const char *const modes[] = {"pane", "tab", "resize", "scroll"};
    const char *m = match_word(arg1(ctx), modes, 4);
    if (!m) {
        out_fmt(ctx, "usage: mode pane|tab|resize|scroll");
        return 0;
    }
    char action[64];
    snprintf(action, sizeof action, "mode.%s", m);
    return apply(ctx, action);
}

static int h_image(args_context_t *ctx)
{
    const char *path = arg1(ctx);
    if (!*path) {
        out_fmt(ctx, "usage: image <path.png>");
        return 0;
    }
    char action[CMD_ACTION_MAX];
    snprintf(action, sizeof action, "tab.new@image:%s", path);
    return apply(ctx, action);
}

static int h_picture(args_context_t *ctx)
{
    return h_image(ctx);
}

static int h_browser(args_context_t *ctx)
{
    const char *url = arg1(ctx);
    char action[CMD_ACTION_MAX];
    if (!*url)
        snprintf(action, sizeof action, "tab.new@browser");
    else
        snprintf(action, sizeof action, "tab.new@browser:%s", url);
    return apply(ctx, action);
}

static int h_cef(args_context_t *ctx)
{
    const char *url = arg1(ctx);
    char action[CMD_ACTION_MAX];
    if (!*url)
        snprintf(action, sizeof action, "tab.new@cef");
    else
        snprintf(action, sizeof action, "tab.new@cef:%s", url);
    return apply(ctx, action);
}

static int h_help(args_context_t *ctx)
{
    if (ctx->idx < ctx->av->count) {
        const char *t = ctx->av->tokens[ctx->idx];
        if (strncmp(t, "tab", strlen(t)) == 0 && strlen(t) <= 3) {
            args_help(stdout, tab_table, 0);
            return 0;
        }
        if (strncmp(t, "pane", strlen(t)) == 0 && strlen(t) <= 4) {
            args_help(stdout, pane_table, 0);
            return 0;
        }
    }
    args_help(stdout, root_table, 0);
    return 0;
}

static int h_copy(args_context_t *ctx)
{
    return apply(ctx, "clipboard.copy");
}

static int h_paste(args_context_t *ctx)
{
    return apply(ctx, "clipboard.paste");
}

static int h_zoom(args_context_t *ctx)
{
    return apply(ctx, "pane.zoom");
}

static int h_theme_dark(args_context_t *ctx)
{
    return apply(ctx, "theme.dark");
}

static int h_theme_light(args_context_t *ctx)
{
    return apply(ctx, "theme.light");
}

static int h_theme_toggle(args_context_t *ctx)
{
    return apply(ctx, "theme.toggle");
}

static int h_tabbar_toggle(args_context_t *ctx)
{
    return apply(ctx, "tabbar.toggle");
}

static int h_bars_toggle(args_context_t *ctx)
{
    return apply(ctx, "bars.toggle");
}

static int h_statusbar_toggle(args_context_t *ctx)
{
    return apply(ctx, "statusbar.toggle");
}

static int h_viewnames_toggle(args_context_t *ctx)
{
    return apply(ctx, "viewnames.toggle");
}

static int h_view_change(args_context_t *ctx)
{
    static const char *const modules[] = {"terminal", "dummy", "picture",
                                          "image", "browser", "cef"};
    const char *m = match_word(arg1(ctx), modules, 6);
    if (!m) {
        out_fmt(ctx,
                "usage: view change terminal|dummy|picture|browser|cef "
                "[url/path]");
        return 0;
    }
    char action[CMD_ACTION_MAX];
    int n = snprintf(action, sizeof action, "view.change@%s", m);
    int base = n;
    for (int i = ctx->idx + 1; i < ctx->av->count; i++) {
        const char *tok = ctx->av->tokens[i];
        if (!tok || !*tok)
            continue;
        char sep = n == base ? ':' : ' ';
        if (n < (int)sizeof action - 1)
            action[n++] = sep;
        int need = (int)strlen(tok);
        if (n + need >= (int)sizeof action)
            need = (int)sizeof action - n - 1;
        if (need <= 0)
            break;
        memcpy(action + n, tok, (size_t)need);
        n += need;
        action[n] = '\0';
    }
    return apply(ctx, action);
}

static int h_view_cmd(args_context_t *ctx, const char *action)
{
    return apply(ctx, action);
}

static int h_view_back(args_context_t *ctx)
{
    return h_view_cmd(ctx, "view.back");
}

static int h_view_forward(args_context_t *ctx)
{
    return h_view_cmd(ctx, "view.forward");
}

static int h_view_reload(args_context_t *ctx)
{
    return h_view_cmd(ctx, "view.reload");
}

static int h_view_navigate(args_context_t *ctx)
{
    const char *url = arg1(ctx);
    if (!*url) {
        out_fmt(ctx, "usage: view navigate <url>");
        return 0;
    }
    char action[CMD_ACTION_MAX];
    snprintf(action, sizeof action, "view.navigate@%s", url);
    return apply(ctx, action);
}

static int h_view_align(args_context_t *ctx)
{
    static const char *const aligns[] = {"left", "center", "right"};
    const char *a = match_word(arg1(ctx), aligns, 3);
    if (!a) {
        out_fmt(ctx, "usage: view align left|center|right");
        return 0;
    }
    char action[64];
    snprintf(action, sizeof action, "view.align@%s", a);
    return apply(ctx, action);
}

static int h_quit(args_context_t *ctx)
{
    return apply(ctx, "quit");
}

static args_command_t tab_table[] = {
    {"new", h_tab_new, NULL, 0, "new tab", NULL},
    {"close", h_tab_close, NULL, 0, "close active tab", NULL},
    {"next", h_tab_next, NULL, 0, "next tab", NULL},
    {"prev", h_tab_prev, NULL, 0, "previous tab", NULL},
    {"select", h_tab_select, NULL, 1, "select tab by index (1-99)", NULL},
    {"send", h_tab_send, NULL, 1, "move active pane to tab N (create if absent)", NULL},
    {NULL, NULL, NULL, 0, NULL, NULL},
};

static args_command_t pane_table[] = {
    {"split-horizontal", h_pane_split_horizontal, NULL, 0,
     "split side by side", NULL},
    {"split-vertical", h_pane_split_vertical, NULL, 0,
     "split stacked", NULL},
    {"split-image", h_pane_split_image, NULL, 1, "split and show a PNG", NULL},
    {"close", h_pane_close, NULL, 0, "close active pane", NULL},
    {"zoom", h_pane_zoom, NULL, 0, "toggle pane zoom", NULL},
    {"next", h_pane_next, NULL, 0, "focus the next pane in this tab", NULL},
    {"prev", h_pane_prev, NULL, 0, "focus the previous pane in this tab", NULL},
    {"focus", h_pane_focus, NULL, 1, "focus left|right|up|down", NULL},
    {"resize", h_pane_resize, NULL, 1, "resize left|right|up|down", NULL},
    {NULL, NULL, NULL, 0, NULL, NULL},
};

static args_command_t theme_table[] = {
    {"dark", h_theme_dark, NULL, 0, "use the VSCode dark theme", NULL},
    {"light", h_theme_light, NULL, 0, "use the VSCode light theme", NULL},
    {"toggle", h_theme_toggle, NULL, 0, "toggle dark/light theme", NULL},
    {NULL, NULL, NULL, 0, NULL, NULL},
};

static args_command_t view_table[] = {
    {"tabs", h_tabbar_toggle, NULL, 0, "show/hide the tab bar", NULL},
    {"status", h_statusbar_toggle, NULL, 0, "show/hide the status bar", NULL},
    {"names", h_viewnames_toggle, NULL, 0, "show/hide view names", NULL},
    {"rename", h_view_rename, NULL, 1, "rename active view (name may contain spaces)",
     NULL},
    {"auto", h_view_autoname, NULL, 0, "use the automatic title for active view",
     NULL},
    {"align", h_view_align, NULL, 1, "align view names left|center|right",
     NULL},
    {"change", h_view_change, NULL, 1,
     "replace active view with terminal|dummy|picture|browser [url]", NULL},
    {"navigate", h_view_navigate, NULL, 1, "navigate the active view to a URL",
     NULL},
    {"back", h_view_back, NULL, 0, "browser: go back", NULL},
    {"forward", h_view_forward, NULL, 0, "browser: go forward", NULL},
    {"reload", h_view_reload, NULL, 0, "browser: reload", NULL},
    {NULL, NULL, NULL, 0, NULL, NULL},
};

static args_command_t root_table[] = {
    {"tab", NULL, tab_table, 0, "tab management", NULL},
    {"pane", NULL, pane_table, 0, "pane management", NULL},
    {"theme", NULL, theme_table, 0, "theme management", NULL},
    {"view", NULL, view_table, 0, "show/hide interface bars", NULL},
    {"mode", h_mode, NULL, 1, "enter key mode pane|tab|resize|scroll", NULL},
    {"image", h_image, NULL, 1, "open a PNG viewer tab", NULL},
    {"picture", h_picture, NULL, 1, "open a picture viewer tab", NULL},
    {"browser", h_browser, NULL, 1, "open a browser tab [url]", NULL},
    {"cef", h_cef, NULL, 1, "open a CEF browser tab [url]", NULL},
    {"zoom", h_zoom, NULL, 0, "toggle active pane zoom", NULL},
    {"copy", h_copy, NULL, 0, "copy the terminal selection", NULL},
    {"paste", h_paste, NULL, 0, "paste the clipboard", NULL},
    {"help", h_help, NULL, 0, "show command tree (optionally: help tab|pane)", NULL},
    {"bars", h_bars_toggle, NULL, 0, "toggle tab and status bars", NULL},
    {"quit", h_quit, NULL, 0, "quit dtm", NULL},
    {NULL, NULL, NULL, 0, NULL, NULL},
};

static const DtmPaletteItem k_palette[] = {
    {"Tab", "New", "Create a new tab", "tab new", "tab.new", false},
    {"Tab", "Close", "Close the active tab", "tab close", "tab.close", false},
    {"Tab", "Next", "Switch to the next tab", "tab next", "tab.next", false},
    {"Tab", "Previous", "Switch to the previous tab", "tab prev", "tab.prev",
     false},
    {"Tab", "Select...", "Select a tab by index", "tab select ", "", true},
    {"Pane", "Split Horizontal", "Split the active pane side by side",
     "pane split-horizontal", "pane.split_horizontal", false},
    {"Pane", "Split Vertical", "Split the active pane stacked",
     "pane split-vertical", "pane.split_vertical", false},
    {"Pane", "Split with PNG...", "Open a PNG provider in a split",
     "pane split-image ", "", true},
    {"Pane", "Close", "Close the active pane", "pane close", "pane.close",
     false},
    {"Pane", "Zoom", "Toggle active pane zoom", "pane zoom", "pane.zoom",
     false},
    {"Pane", "Next Pane", "Focus the next pane in this tab", "pane next",
     "pane.next", false},
    {"Pane", "Previous Pane", "Focus the previous pane in this tab",
     "pane prev", "pane.prev", false},
    {"Pane", "Focus Left", "Focus the pane on the left", "pane focus left",
     "pane.focus_left", false},
    {"Pane", "Focus Right", "Focus the pane on the right", "pane focus right",
     "pane.focus_right", false},
    {"Pane", "Focus Up", "Focus the pane above", "pane focus up",
     "pane.focus_up", false},
    {"Pane", "Focus Down", "Focus the pane below", "pane focus down",
     "pane.focus_down", false},
    {"Pane", "Resize Left", "Move the divider to the left",
     "pane resize left", "pane.resize_left", false},
    {"Pane", "Resize Right", "Move the divider to the right",
     "pane resize right", "pane.resize_right", false},
    {"Pane", "Resize Up", "Move the divider up", "pane resize up",
     "pane.resize_up", false},
    {"Pane", "Resize Down", "Move the divider down", "pane resize down",
     "pane.resize_down", false},
    {"Mode", "Pane Mode", "Enter pane key mode", "mode pane", "mode.pane",
     false},
    {"Mode", "Tab Mode", "Enter tab key mode", "mode tab", "mode.tab", false},
    {"Mode", "Resize Mode", "Enter resize key mode", "mode resize",
     "mode.resize", false},
    {"Mode", "Scroll Mode", "Enter scroll key mode", "mode scroll",
     "mode.scroll", false},
    {"Picture", "Open Tab...", "Open a picture viewer in a new tab",
     "picture ", "", true},
    {"Browser", "Open Tab...", "Open a web browser in a new tab",
     "browser ", "", true},
    {"Browser", "CEF Open Tab...", "Open a CEF browser in a new tab",
     "cef ", "", true},
    {"Clipboard", "Copy", "Copy the terminal selection", "copy",
     "clipboard.copy", false},
    {"Clipboard", "Paste", "Paste the clipboard", "paste", "clipboard.paste",
     false},
    {"Theme", "Toggle Dark/Light",
     "Switch between the VSCode dark and light themes", "theme toggle",
     "theme.toggle", false},
    {"Theme", "Dark", "Use the VSCode dark theme", "theme dark", "theme.dark",
     false},
    {"Theme", "Light", "Use the VSCode light theme", "theme light",
     "theme.light", false},
    {"View", "Toggle Bars", "Show or hide the tab and status bars", "bars",
     "bars.toggle", false},
    {"View", "Toggle Tab Bar", "Show or hide the tab bar", "view tabs",
     "tabbar.toggle", false},
    {"View", "Toggle Status Bar", "Show or hide the status bar",
     "view status", "statusbar.toggle", false},
    {"View", "Toggle View Names", "Show view names on pane borders",
     "view names", "viewnames.toggle", false},
    {"View", "Rename View...", "Set a custom name for the active view",
     "view rename ", "", true},
    {"View", "Use Automatic View Name",
     "Use the terminal/file title as the active view name", "view auto",
     "view.autoname", false},
    {"View", "Align View Names Left", "Place view names at the left edge",
     "view align left", "view.align@left", false},
    {"View", "Align View Names Center", "Place view names at the center",
     "view align center", "view.align@center", false},
    {"View", "Align View Names Right", "Place view names at the right edge",
     "view align right", "view.align@right", false},
    {"View", "Change to...", "Replace the active view module",
     "", "", false, "view.change"},
    {"View", "Navigate To...", "Navigate the active browser view to a URL",
     "view navigate ", "", true},
    {"View", "Back", "Browser: go back in history", "view back",
     "view.back", false},
    {"View", "Forward", "Browser: go forward in history", "view forward",
     "view.forward", false},
    {"View", "Reload", "Browser: reload the page", "view reload",
     "view.reload", false},
    {"Help", "Show Command Tree", "Show commands and subcommands", "help", "",
     false},
    {"Application", "Quit", "Quit dtm", "quit", "quit", false},
};

static const DtmPaletteItem k_view_change_menu[] = {
    {NULL, "Terminal", "Replace the active view with a terminal",
     "view change terminal", "view.change@terminal", false, NULL},
    {NULL, "Dummy", "Replace the active view with an empty dummy",
     "view change dummy", "view.change@dummy", false, NULL},
    {NULL, "Picture", "Replace the active view with an empty picture",
     "view change picture", "view.change@picture", false, NULL},
    {NULL, "Picture File...",
     "Replace the active view with a picture loaded from a file",
     "view change picture ", "", true, NULL},
    {NULL, "Browser", "Replace the active view with a web browser",
     "view change browser", "view.change@browser", false, NULL},
    {NULL, "Browser URL...",
     "Replace the active view with a browser opened at a URL",
     "view change browser ", "", true, NULL},
    {NULL, "CEF Browser", "Replace the active view with a CEF browser",
     "view change cef", "view.change@cef", false, NULL},
    {NULL, "CEF Browser URL...",
     "Replace the active view with a CEF browser at a URL",
     "view change cef ", "", true, NULL},
};

const DtmPaletteItem *dtm_commands_submenu(const char *id, int *count)
{
    if (id && strcmp(id, "view.change") == 0) {
        if (count)
            *count = (int)DTM_ARRAY_LEN(k_view_change_menu);
        return k_view_change_menu;
    }
    if (count)
        *count = 0;
    return NULL;
}

const DtmPaletteItem *dtm_commands_palette(int *count)
{
    if (count)
        *count = (int)DTM_ARRAY_LEN(k_palette);
    return k_palette;
}

static void filter_capture(const char *cap, char *out, size_t outsz)
{
    size_t o = 0;
    if (outsz == 0)
        return;
    out[0] = '\0';
    const char *p = cap;
    while (*p) {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        char line[512];
        if (len >= sizeof line)
            len = sizeof line - 1;
        memcpy(line, p, len);
        line[len] = '\0';
        while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == ' '))
            line[--len] = '\0';

        bool noise = strstr(line, "└─") != NULL ||
                     strstr(line, "[__call]") != NULL ||
                     strstr(line, "error: command execution") != NULL;
        bool blank = true;
        for (size_t i = 0; i < len; i++) {
            if (!isspace((unsigned char)line[i])) {
                blank = false;
                break;
            }
        }
        if (!noise && !blank) {
            size_t need = len + 1;
            if (o + need + 1 < outsz) {
                memcpy(out + o, line, len);
                o += len;
                out[o++] = '\n';
                out[o] = '\0';
            }
        }
        if (!e)
            break;
        p = e + 1;
    }
    if (o > 0)
        out[o - 1] = '\0';
}

int dtm_commands_execute(DtmCommandHost *host, const char *line)
{
    if (!host || !line)
        return -1;
    char buf[MAX_LINE];
    snprintf(buf, sizeof buf, "%s", line);
    args_argv_t av;
    memset(&av, 0, sizeof av);
    args_context_t ctx = {
        .command = root_table,
        .data = host,
        .line = buf,
        .av = &av,
        .idx = 0,
        .depth = 0,
        .repl = NULL,
    };
    if (args_tokenize(&ctx) == 0)
        return 0;

    fflush(stdout);
    int saved = -1;
    int p[2] = {-1, -1};
    bool captured = false;
    /* O_CLOEXEC: children spawned by a command (CEF subprocesses, viewers)
     * must not inherit the write end, otherwise the read below blocks until
     * every one of them exits. */
    if (pipe2(p, O_CLOEXEC) == 0) {
        saved = dup(STDOUT_FILENO);
        if (saved >= 0) {
            dup2(p[1], STDOUT_FILENO);
            close(p[1]);
            p[1] = -1;
            captured = true;
        } else {
            close(p[0]);
            close(p[1]);
            p[0] = p[1] = -1;
        }
    }

    int rc = args_dispatch(&ctx);
    fflush(stdout);

    char cap[CMD_CAPTURE_MAX];
    cap[0] = '\0';
    size_t caplen = 0;
    if (captured) {
        dup2(saved, STDOUT_FILENO);
        close(saved);
        fcntl(p[0], F_SETFL, O_NONBLOCK);
        ssize_t n;
        while (caplen + 1 < sizeof cap &&
               (n = read(p[0], cap + caplen, sizeof cap - 1 - caplen)) > 0)
            caplen += (size_t)n;
        cap[caplen] = '\0';
        close(p[0]);
    }

    char filtered[2048];
    filter_capture(cap, filtered, sizeof filtered);
    if (rc < 0 && filtered[0] == '\0')
        snprintf(filtered, sizeof filtered, "error: command failed");
    if (filtered[0] && host->output)
        host->output(host->user, filtered);
    return rc;
}

bool dtm_commands_completions(const char *line, int cursor, DtmCompletion *out,
                             char *msg, size_t msg_cap)
{
    if (!line || !out)
        return false;
    memset(out, 0, sizeof *out);
    if (msg && msg_cap)
        msg[0] = '\0';
    int len = (int)strlen(line);
    if (cursor < 0) cursor = 0;
    if (cursor > len) cursor = len;

    int tok_start = cursor;
    while (tok_start > 0 && !isspace((unsigned char)line[tok_start - 1]))
        tok_start--;
    int tok_end = cursor;
    while (tok_end < len && !isspace((unsigned char)line[tok_end]))
        tok_end++;
    out->start = tok_start;
    out->end = tok_end;

    args_command_t *table = root_table;
    int i = 0;
    while (i < tok_start) {
        while (i < tok_start && isspace((unsigned char)line[i]))
            i++;
        int s = i;
        while (i < tok_start && !isspace((unsigned char)line[i]))
            i++;
        if (i == s)
            break;
        char tok[64];
        int n = i - s;
        if (n >= (int)sizeof tok)
            n = sizeof tok - 1;
        memcpy(tok, line + s, (size_t)n);
        tok[n] = '\0';
        int idx = args_find(tok, table, args_command_t, name, ARGS_NT);
        if (idx < 0) {
            if (msg && msg_cap)
                snprintf(msg, msg_cap, "no such command: %s", tok);
            return false;
        }
        args_command_t *cmd = &table[idx];
        if (cmd->fn != NULL) {
            if (msg && msg_cap)
                snprintf(msg, msg_cap, "no completion for arguments");
            return false;
        }
        if (cmd->next == NULL)
            return false;
        table = cmd->next;
    }

    char partial[64];
    int plen = cursor - tok_start;
    if (plen >= (int)sizeof partial)
        plen = sizeof partial - 1;
    memcpy(partial, line + tok_start, (size_t)plen);
    partial[plen] = '\0';

    for (int k = 0; table[k].name != NULL &&
                    out->count < DTM_COMPLETION_MAX; k++) {
        if (strncmp(table[k].name, partial, (size_t)plen) == 0)
            out->items[out->count++] = table[k].name;
    }
    if (out->count == 0) {
        if (msg && msg_cap)
            snprintf(msg, msg_cap, "no matches for '%s'", partial);
        return false;
    }

    size_t common = strlen(out->items[0]);
    for (int k = 1; k < out->count; k++) {
        size_t j = 0;
        while (j < common && out->items[k][j] == out->items[0][j])
            j++;
        common = j;
    }
    if (common >= sizeof out->common)
        common = sizeof out->common - 1;
    memcpy(out->common, out->items[0], common);
    out->common[common] = '\0';

    if (msg && msg_cap && out->count > 1) {
        size_t m = 0;
        m += (size_t)snprintf(msg + m, msg_cap - m, "matches:");
        for (int k = 0; k < out->count && m + 1 < msg_cap; k++)
            m += (size_t)snprintf(msg + m, msg_cap - m, " %s",
                                  out->items[k]);
    }
    return true;
}

bool dtm_commands_complete(const char *line, int cursor, char *out_line,
                          size_t out_cap, int *out_cursor, char *msg,
                          size_t msg_cap)
{
    if (!line || !out_line || !out_cursor || !msg || out_cap == 0 || msg_cap == 0)
        return false;
    out_line[0] = '\0';
    msg[0] = '\0';

    DtmCompletion c;
    if (!dtm_commands_completions(line, cursor, &c, msg, msg_cap))
        return false;

    int len = (int)strlen(line);
    if (cursor > len) cursor = len;
    const char *repl = c.count == 1 ? c.items[0] : c.common;
    size_t repl_len = strlen(repl);
    size_t new_len = (size_t)len - (size_t)(c.end - c.start) + repl_len;
    if (new_len + 2 > out_cap)
        return false;

    size_t o = 0;
    memcpy(out_line + o, line, (size_t)c.start);
    o += (size_t)c.start;
    memcpy(out_line + o, repl, repl_len);
    o += repl_len;
    memcpy(out_line + o, line + c.end, (size_t)(len - c.end));
    o += (size_t)(len - c.end);
    *out_cursor = c.start + (int)repl_len;

    bool changed = (c.end - c.start != (int)repl_len) ||
                   strncmp(line + c.start, repl, repl_len) != 0;
    if (c.count == 1 && cursor == c.end && c.end == len) {
        out_line[o++] = ' ';
        *out_cursor = *out_cursor + 1;
        changed = true;
    }
    out_line[o] = '\0';
    return changed;
}
