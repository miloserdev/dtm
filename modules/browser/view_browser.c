#include "dtm/browser.h"
#include "dtm/pane.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    DtmViewHost *host;
    DtmBrowser *b;
    DtmRect content;
    uint8_t *frame;
    int fw, fh;
    uint64_t tag;
    uint64_t tag_base;
    char title[256];
    char status[256];
    bool dead;
} BrowserView;

static void on_frame(void *user, const uint8_t *rgba, int w, int h)
{
    BrowserView *v = user;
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
    BrowserView *v = user;
    if (!title)
        return;
    snprintf(v->title, sizeof v->title, "%s", title);
    if (v->host->title)
        v->host->title(v->host->user, v->title);
}

static void on_status(void *user, const char *text)
{
    BrowserView *v = user;
    if (!text)
        return;
    snprintf(v->status, sizeof v->status, "%s", text);
    if (v->host->redraw)
        v->host->redraw(v->host->user);
}

static void bv_destroy(DtmPaneView *view)
{
    BrowserView *v = view->impl;
    if (!v)
        return;
    dtm_browser_destroy(v->b);
    free(v->frame);
    free(v);
    free(view);
}

static void bv_layout(DtmPaneView *view, DtmRect content, int cell_w,
                      int cell_h)
{
    (void)cell_w;
    (void)cell_h;
    BrowserView *v = view->impl;
    v->content = content;
    int w = (int)content.w;
    int h = (int)content.h;
    if (w > 0 && h > 0)
        dtm_browser_resize(v->b, w, h);
}

static void draw_center_text(DtmScene *scene, DtmRect r, const char *text)
{
    DtmColor c = {0xaa, 0xb2, 0xc0, 0xff};
    int len = (int)strlen(text);
    if (len <= 0)
        return;
    float cw = (float)len * 9.0f;
    float x = r.x + (r.w - cw) * 0.5f;
    float y = r.y + r.h * 0.5f - 10.0f;
    for (int i = 0; i < len; i++) {
        dtm_scene_glyph(scene, (DtmRect){x + (float)i * 9.0f, y, 9.0f, 20.0f},
                       (uint32_t)(unsigned char)text[i], c, false, false, 0.0f,
                       NULL);
    }
}

static void bv_render(DtmPaneView *view, DtmScene *scene, const DtmConfig *cfg,
                      bool focused)
{
    (void)focused;
    BrowserView *v = view->impl;
    dtm_scene_clip(scene, v->content);
    dtm_scene_rect(scene, v->content, cfg->bg);
    if (v->frame && v->fw > 0 && v->fh > 0) {
        dtm_scene_image(scene, v->content, v->frame, v->fw, v->fh,
                        v->tag_base + (v->tag & 0xffffff));
    } else {
        draw_center_text(scene, v->content,
                         v->status[0] ? v->status : "browser starting...");
    }
    dtm_scene_clip(scene, (DtmRect){0.0f, 0.0f, (float)scene->width,
                                  (float)scene->height});
}

static bool bv_key(DtmPaneView *view, uint32_t keysym, uint8_t mods,
                   bool pressed, bool repeat)
{
    BrowserView *v = view->impl;
    return dtm_browser_key(v->b, keysym, mods, pressed, repeat);
}

static void bv_text(DtmPaneView *view, const char *utf8)
{
    BrowserView *v = view->impl;
    dtm_browser_text(v->b, utf8);
}

static void bv_paste(DtmPaneView *view, const char *utf8)
{
    BrowserView *v = view->impl;
    dtm_browser_paste(v->b, utf8);
}

static void bv_mouse(DtmPaneView *view, DtmMouseAction action, int button, int x,
                     int y, uint8_t mods, int clicks)
{
    BrowserView *v = view->impl;
    dtm_browser_mouse(v->b, (int)action, button,
                     x - (int)v->content.x, y - (int)v->content.y, mods,
                     clicks);
}

static void bv_scroll(DtmPaneView *view, int lines, int x, int y)
{
    BrowserView *v = view->impl;
    dtm_browser_wheel(v->b, x - (int)v->content.x, y - (int)v->content.y, 0.0f,
                     (float)-lines * 20.0f);
}

static void bv_navigate(DtmPaneView *view, const char *url)
{
    BrowserView *v = view->impl;
    dtm_browser_navigate(v->b, url);
    snprintf(v->title, sizeof v->title, "%s", url ? url : "");
}

static void bv_command(DtmPaneView *view, const char *cmd)
{
    BrowserView *v = view->impl;
    dtm_browser_command(v->b, cmd);
}

static const char *bv_title(DtmPaneView *view)
{
    BrowserView *v = view->impl;
    return v->title[0] ? v->title : "browser";
}

static int bv_fd(DtmPaneView *view)
{
    BrowserView *v = view->impl;
    return dtm_browser_fd(v->b);
}

static void bv_pump(DtmPaneView *view)
{
    BrowserView *v = view->impl;
    dtm_browser_pump(v->b);
}

/* Keep the pane open so startup/connection errors stay visible. */
static bool bv_dead(DtmPaneView *view)
{
    (void)view;
    return false;
}

static const DtmViewVtbl k_browser_vtbl = {
    .type = "browser",
    .destroy = bv_destroy,
    .layout = bv_layout,
    .render = bv_render,
    .key = bv_key,
    .text = bv_text,
    .paste = bv_paste,
    .mouse = bv_mouse,
    .scroll = bv_scroll,
    .navigate = bv_navigate,
    .command = bv_command,
    .cursor_info = NULL,
    .selection = NULL,
    .title = bv_title,
    .fd = bv_fd,
    .pump = bv_pump,
    .flush = NULL,
    .dead = bv_dead,
};

DtmPaneView *dtm_view_browser_new(DtmViewHost *host, const char *arg,
                                const DtmConfig *cfg, char *err, size_t errsz)
{
    (void)cfg;
    BrowserView *v = calloc(1, sizeof *v);
    DtmPaneView *view = calloc(1, sizeof *view);
    if (!v || !view) {
        free(v);
        free(view);
        snprintf(err, errsz, "out of memory");
        return NULL;
    }
    v->host = host;
    v->tag_base = dtm_scene_tag_base();
    v->dead = false;
    view->vt = &k_browser_vtbl;
    view->impl = v;
    view->host = host;

    DtmBrowserCallbacks cb = {
        .on_frame = on_frame,
        .on_title = on_title,
        .on_status = on_status,
    };
    v->b = dtm_browser_spawn(arg && *arg ? arg : NULL, &cb, v, err, errsz);
    if (!v->b) {
        free(v);
        free(view);
        return NULL;
    }
    return view;
}
