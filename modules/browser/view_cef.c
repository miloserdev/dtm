#include "dtm/browser.h"

#include <xkbcommon/xkbcommon-keysyms.h>
#include "dtm/cef_browser.h"
#include "dtm/pane.h"

#include <stdlib.h>
#include <string.h>

#define TOOLBAR_H 30
#define ADDR_MAX 500

typedef struct {
    DtmViewHost *host;
    DtmCefBrowser *b;
    DtmRect content;
    uint8_t *frame;
    int fw, fh;
    uint64_t tag;
    uint64_t tag_base;
    char title[256];
    char address[ADDR_MAX + 8];
    bool addr_active;
    int addr_pos;
    char status[256];
    bool show_toolbar;
    int th;
    bool wheel_reverse;
    float wheel_step;
} CefView;

/* ------------------------------------------------------------- callbacks */

static void on_frame(void *user, const uint8_t *rgba, int w, int h)
{
    CefView *v = user;
    if (v->fw != w || v->fh != h) {
        uint8_t *nf = malloc((size_t)w * (size_t)h * 4);
        if (!nf)
            return;
        free(v->frame);
        v->frame = nf;
        v->fw = w;
        v->fh = h;
    }
    memcpy(v->frame, rgba, (size_t)w * (size_t)h * 4);
    v->tag++;
    if (v->host->redraw)
        v->host->redraw(v->host->user);
}

static void on_title(void *user, const char *title)
{
    CefView *v = user;
    if (!title)
        return;
    snprintf(v->title, sizeof v->title, "%s", title);
    if (v->host->title)
        v->host->title(v->host->user, v->title);
}

static void on_popup(void *user, const char *url)
{
    CefView *v = user;
    if (!v->host->open_view || !url || !*url)
        return;
    char spec[640];
    snprintf(spec, sizeof spec, "cef:%.620s", url);
    v->host->open_view(v->host->user, spec);
}

static void on_address(void *user, const char *url)
{
    CefView *v = user;
    if (!url)
        return;
    if (!v->addr_active) {
        snprintf(v->address, sizeof v->address, "%s", url);
        v->addr_pos = (int)strlen(v->address);
        if (v->host->redraw)
            v->host->redraw(v->host->user);
    }
}

static void on_status(void *user, const char *text)
{
    CefView *v = user;
    if (!text)
        return;
    snprintf(v->status, sizeof v->status, "%s", text);
    if (v->host->redraw)
        v->host->redraw(v->host->user);
}

/* ------------------------------------------------------------- helpers */

static int toolbar_h(CefView *v)
{
    if (!v->show_toolbar)
        return 0;
    return v->content.h >= (float)(v->th + 40) ? v->th : 0;
}

static DtmRect browser_rect(CefView *v)
{
    DtmRect r = v->content;
    int th = toolbar_h(v);
    r.y += (float)th;
    r.h -= (float)th;
    return r;
}

static bool is_scheme(const char *url)
{
    for (const char *p = url; *p; p++) {
        if (*p == ':')
            return p > url;
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
              (*p >= '0' && *p <= '9') || *p == '+' || *p == '-' ||
              *p == '.'))
            return false;
    }
    return false;
}

static void addr_commit(CefView *v)
{
    if (!v->address[0])
        return;
    char url[ADDR_MAX + 16];
    if (!is_scheme(v->address))
        snprintf(url, sizeof url, "https://%s", v->address);
    else
        snprintf(url, sizeof url, "%s", v->address);
    dtm_cef_navigate(v->b, url);
    v->addr_active = false;
    if (v->host->redraw)
        v->host->redraw(v->host->user);
}

static void addr_backspace(CefView *v)
{
    int len = (int)strlen(v->address);
    if (v->addr_pos <= 0)
        return;
    int start = 0;
    int prev = 0;
    while (start < v->addr_pos) {
        uint32_t cp = 0;
        int adv = dtm_utf8_decode(v->address + start, v->addr_pos - start, &cp);
        if (adv <= 0)
            break;
        prev = start;
        start += adv;
    }
    memmove(v->address + prev, v->address + v->addr_pos,
            (size_t)(len - v->addr_pos) + 1);
    v->addr_pos = prev;
}

/* ----------------------------------------------------------------- input */

static bool cv_key(DtmPaneView *view, uint32_t keysym, uint8_t mods,
                   bool pressed, bool repeat)
{
    (void)repeat;
    CefView *v = view->impl;
    if (!pressed)
        return false;
    if (v->addr_active) {
        switch (keysym) {
        case XKB_KEY_Return:
        case XKB_KEY_KP_Enter:
            addr_commit(v);
            return true;
        case XKB_KEY_Escape:
            v->addr_active = false;
            if (v->host->redraw)
                v->host->redraw(v->host->user);
            return true;
        case XKB_KEY_BackSpace:
            addr_backspace(v);
            if (v->host->redraw)
                v->host->redraw(v->host->user);
            return true;
        case XKB_KEY_Left:
            if (v->addr_pos > 0) {
                int start = 0, prev = 0;
                while (start < v->addr_pos) {
                    uint32_t cp = 0;
                    int adv = dtm_utf8_decode(v->address + start,
                                              v->addr_pos - start, &cp);
                    if (adv <= 0)
                        break;
                    prev = start;
                    start += adv;
                }
                v->addr_pos = prev;
            }
            if (v->host->redraw)
                v->host->redraw(v->host->user);
            return true;
        case XKB_KEY_Right:
            if (v->addr_pos < (int)strlen(v->address)) {
                uint32_t cp = 0;
                int adv =
                    dtm_utf8_decode(v->address + v->addr_pos,
                                   (int)strlen(v->address) - v->addr_pos, &cp);
                v->addr_pos += adv > 0 ? adv : 1;
            }
            if (v->host->redraw)
                v->host->redraw(v->host->user);
            return true;
        case XKB_KEY_Home:
            v->addr_pos = 0;
            if (v->host->redraw)
                v->host->redraw(v->host->user);
            return true;
        case XKB_KEY_End:
            v->addr_pos = (int)strlen(v->address);
            if (v->host->redraw)
                v->host->redraw(v->host->user);
            return true;
        default: {
            bool plain = ((keysym >= 0x20 && keysym <= 0x7e) ||
                          (keysym >= 0xa0 && keysym <= 0x10ffff)) &&
                         !(mods & (DTM_MOD_CTRL | DTM_MOD_ALT | DTM_MOD_SUPER));
            if (plain)
                return false; /* text arrives via cv_text */
            /* a lone modifier press must not end address editing */
            switch (keysym) {
            case XKB_KEY_Shift_L:
            case XKB_KEY_Shift_R:
            case XKB_KEY_Control_L:
            case XKB_KEY_Control_R:
            case XKB_KEY_Alt_L:
            case XKB_KEY_Alt_R:
            case XKB_KEY_Super_L:
            case XKB_KEY_Super_R:
            case XKB_KEY_Meta_L:
            case XKB_KEY_Meta_R:
            case XKB_KEY_Caps_Lock:
            case XKB_KEY_ISO_Level3_Shift:
                return true;
            }
            /* shortcuts (Alt+Left/Right, Ctrl+R, ...) navigate: leave the
             * address bar and let the browser handle them */
            v->addr_active = false;
            if (v->host->redraw)
                v->host->redraw(v->host->user);
            return dtm_cef_key(v->b, keysym, mods, pressed, repeat);
        }
        }
    }
    return dtm_cef_key(v->b, keysym, mods, pressed, repeat);
}

static void cv_text(DtmPaneView *view, const char *utf8)
{
    CefView *v = view->impl;
    if (!utf8 || !*utf8)
        return;
    if (v->addr_active) {
        int len = (int)strlen(v->address);
        int add = (int)strlen(utf8);
        if (len + add > ADDR_MAX)
            add = ADDR_MAX - len;
        if (add <= 0)
            return;
        memmove(v->address + v->addr_pos + add, v->address + v->addr_pos,
                (size_t)(len - v->addr_pos) + 1);
        memcpy(v->address + v->addr_pos, utf8, (size_t)add);
        v->addr_pos += add;
        if (v->host->redraw)
            v->host->redraw(v->host->user);
        return;
    }
    dtm_cef_text(v->b, utf8);
}

static void cv_paste(DtmPaneView *view, const char *utf8)
{
    CefView *v = view->impl;
    if (!utf8)
        return;
    if (v->addr_active)
        cv_text(view, utf8);
    else
        dtm_cef_paste(v->b, utf8);
}

static void cv_mouse(DtmPaneView *view, DtmMouseAction action, int button, int x,
                     int y, uint8_t mods, int clicks)
{
    CefView *v = view->impl;
    int lx = x - (int)v->content.x;
    int ly = y - (int)v->content.y;
    int th = toolbar_h(v);
    if (ly < th) {
        if (action != DTM_MOUSE_PRESS)
            return;
        if (lx >= 2 && lx < 26) {
            v->addr_active = false;
            dtm_cef_command(v->b, "back");
        } else if (lx >= 28 && lx < 52) {
            v->addr_active = false;
            dtm_cef_command(v->b, "forward");
        } else if (lx >= 54 && lx < 78) {
            v->addr_active = false;
            dtm_cef_command(v->b, "reload");
        } else {
            v->addr_active = true;
            v->addr_pos = (int)strlen(v->address);
        }
        if (v->host->redraw)
            v->host->redraw(v->host->user);
        return;
    }
    /* clicking the page leaves address editing, so navigation events update
     * the address bar again */
    v->addr_active = false;
    dtm_cef_mouse(v->b, (int)action, button, lx, ly - th, mods, clicks);
}

static void cv_scroll(DtmPaneView *view, int lines, int x, int y)
{
    CefView *v = view->impl;
    int lx = x - (int)v->content.x;
    int ly = y - (int)v->content.y;
    int th = toolbar_h(v);
    if (ly < th)
        return;
    float dy = (float)-lines * v->wheel_step;
    if (v->wheel_reverse)
        dy = -dy;
    dtm_cef_wheel(v->b, lx, ly - th, 0.0f, dy);
}

/* ----------------------------------------------------------------- view */

static void cv_destroy(DtmPaneView *view)
{
    CefView *v = view->impl;
    if (!v)
        return;
    dtm_cef_destroy(v->b);
    free(v->frame);
    free(v);
    free(view);
}

static void cv_layout(DtmPaneView *view, DtmRect content, int cell_w,
                      int cell_h)
{
    (void)cell_w;
    (void)cell_h;
    CefView *v = view->impl;
    v->content = content;
    DtmRect r = browser_rect(v);
    if (r.w > 0 && r.h > 0)
        dtm_cef_resize(v->b, (int)r.w, (int)r.h);
}

static void draw_toolbar(CefView *v, DtmScene *scene, const DtmConfig *cfg)
{
    int th = toolbar_h(v);
    if (th <= 0)
        return;
    DtmRect bar = {v->content.x, v->content.y, v->content.w, (float)th};
    dtm_scene_rect(scene, bar, cfg->tabbar_bg);

    DtmColor fg = cfg->fg;
    DtmColor btn = cfg->border;
    static const uint32_t icons[3] = {0x2190, 0x2192, 0x21BB}; /* ← → ↻ */
    for (int i = 0; i < 3; i++) {
        DtmRect z = {v->content.x + 2.0f + (float)i * 26.0f,
                    v->content.y + 3.0f, 22.0f, (float)th - 6.0f};
        dtm_scene_rect(scene, z, btn);
        dtm_scene_glyph(scene, (DtmRect){z.x + 3.0f, z.y + 2.0f, 16.0f, 16.0f},
                       icons[i], fg, true, false, 0.0f, NULL);
    }

    DtmRect addr = {v->content.x + 82.0f, v->content.y + 5.0f,
                   v->content.w - 90.0f, (float)th - 10.0f};
    dtm_scene_rect(scene, addr, cfg->border);
    dtm_scene_clip(scene, addr);
    if (v->address[0] || v->addr_active) {
        int len = (int)strlen(v->address);
        float x = addr.x + 5.0f;
        for (int i = 0; i < len && x < addr.x + addr.w - 14.0f; i++) {
            dtm_scene_glyph(scene, (DtmRect){x, addr.y + 3.0f, 9.0f, 16.0f},
                           (uint32_t)(unsigned char)v->address[i], fg, false,
                           false, 0.0f, NULL);
            x += 8.0f;
        }
        if (v->addr_active) {
            float caret = addr.x + 5.0f + (float)v->addr_pos * 8.0f;
            if (caret > addr.x + addr.w - 2.0f)
                caret = addr.x + addr.w - 2.0f;
            dtm_scene_rect(scene,
                          (DtmRect){caret, addr.y + 3.0f, 2.0f, 14.0f}, fg);
        }
    }
    dtm_scene_clip(scene, (DtmRect){0.0f, 0.0f, (float)scene->width,
                                  (float)scene->height});
}

static void cv_render(DtmPaneView *view, DtmScene *scene, const DtmConfig *cfg,
                      bool focused)
{
    (void)focused;
    CefView *v = view->impl;
    dtm_scene_clip(scene, v->content);
    dtm_scene_rect(scene, v->content, cfg->bg);
    draw_toolbar(v, scene, cfg);
    DtmRect r = browser_rect(v);
    if (v->frame && v->fw > 0 && v->fh > 0) {
        dtm_scene_image(scene, r, v->frame, v->fw, v->fh,
                        v->tag_base + (v->tag & 0xffffff));
    } else if (v->status[0]) {
        int len = (int)strlen(v->status);
        float x = r.x + 8.0f;
        float y = r.y + r.h * 0.5f - 10.0f;
        for (int i = 0; i < len && x < r.x + r.w - 16.0f; i++) {
            dtm_scene_glyph(scene, (DtmRect){x, y, 9.0f, 20.0f},
                           (uint32_t)(unsigned char)v->status[i], cfg->fg,
                           false, false, 0.0f, NULL);
            x += 8.0f;
        }
    }
    dtm_scene_clip(scene, (DtmRect){0.0f, 0.0f, (float)scene->width,
                                  (float)scene->height});
}

static void cv_navigate(DtmPaneView *view, const char *url)
{
    CefView *v = view->impl;
    if (!url)
        return;
    snprintf(v->address, sizeof v->address, "%s", url);
    v->addr_pos = (int)strlen(v->address);
    v->addr_active = false;
    dtm_cef_navigate(v->b, url);
    if (v->host->redraw)
        v->host->redraw(v->host->user);
}

static void cv_command(DtmPaneView *view, const char *cmd)
{
    CefView *v = view->impl;
    v->addr_active = false;
    dtm_cef_command(v->b, cmd);
    if (v->host->redraw)
        v->host->redraw(v->host->user);
}

static const char *cv_title(DtmPaneView *view)
{
    CefView *v = view->impl;
    return v->title[0] ? v->title : "browser";
}

static bool cv_dead(DtmPaneView *view)
{
    (void)view;
    return false; /* keep the pane open to show load errors */
}

static const DtmViewVtbl k_cef_vtbl = {
    .type = "cef",
    .destroy = cv_destroy,
    .layout = cv_layout,
    .render = cv_render,
    .key = cv_key,
    .text = cv_text,
    .paste = cv_paste,
    .mouse = cv_mouse,
    .scroll = cv_scroll,
    .navigate = cv_navigate,
    .command = cv_command,
    .cursor_info = NULL,
    .selection = NULL,
    .title = cv_title,
    .fd = NULL,
    .pump = NULL,
    .flush = NULL,
    .dead = cv_dead,
};

DtmPaneView *dtm_view_cef_new(DtmViewHost *host, const char *arg,
                            const DtmConfig *cfg, char *err, size_t errsz)
{
    CefView *v = calloc(1, sizeof *v);
    DtmPaneView *view = calloc(1, sizeof *view);
    if (!v || !view) {
        free(v);
        free(view);
        snprintf(err, errsz, "out of memory");
        return NULL;
    }
    v->host = host;
    v->tag_base = dtm_scene_tag_base();
    view->vt = &k_cef_vtbl;
    view->impl = v;
    view->host = host;
    v->show_toolbar = !cfg || cfg->cef_toolbar;
    v->th = (cfg && cfg->cef_toolbar_height > 0) ? cfg->cef_toolbar_height
                                                 : TOOLBAR_H;
    v->wheel_reverse = cfg && cfg->cef_wheel_reverse;
    v->wheel_step = (cfg && cfg->cef_wheel_step > 0.0f) ? cfg->cef_wheel_step
                                                        : 20.0f;

    DtmBrowserCallbacks cb = {
        .on_frame = on_frame,
        .on_title = on_title,
        .on_address = on_address,
        .on_status = on_status,
        .on_popup = on_popup,
    };
    const char *url = (arg && *arg) ? arg : NULL;
    if (!url && cfg && cfg->cef_homepage[0])
        url = cfg->cef_homepage;
    v->b = dtm_cef_spawn(url, &cb, v, err, errsz);
    if (!v->b) {
        free(v);
        free(view);
        return NULL;
    }
    return view;
}
