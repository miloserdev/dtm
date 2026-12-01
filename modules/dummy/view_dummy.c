#include "cterm/pane.h"

typedef struct {
    CtViewHost *host;
    CtRect content;
    int cell_w, cell_h;
} DummyView;

static const char *k_dummy_title = "dummy";

static void dv_destroy(CtPaneView *view)
{
    free(view->impl);
    free(view);
}

static void dv_layout(CtPaneView *view, CtRect content, int cell_w, int cell_h)
{
    DummyView *v = view->impl;
    v->content = content;
    v->cell_w = cell_w;
    v->cell_h = cell_h;
}

static void dv_render(CtPaneView *view, CtScene *scene, const CtConfig *cfg,
                      bool focused)
{
    (void)focused;
    DummyView *v = view->impl;
    if (v->cell_w <= 0 || v->cell_h <= 0)
        return;
    int len = (int)strlen(k_dummy_title);
    float width = (float)(len * v->cell_w);
    float x = v->content.x + (v->content.w - width) * 0.5f;
    float y = v->content.y + (v->content.h - (float)v->cell_h) * 0.5f;
    CtColor col = ct_color_alpha(cfg->fg, 0.35f);
    for (int i = 0; i < len; i++)
        ct_scene_glyph(scene,
                       (CtRect){x + (float)(i * v->cell_w), y,
                                (float)v->cell_w, (float)v->cell_h},
                       (uint8_t)k_dummy_title[i], col, false, false, 0.0f,
                       NULL);
}

static bool dv_key(CtPaneView *view, uint32_t keysym, uint8_t mods,
                   bool pressed, bool repeat)
{
    (void)view;
    (void)keysym;
    (void)mods;
    (void)pressed;
    (void)repeat;
    return false;
}

static void dv_text(CtPaneView *view, const char *utf8)
{
    (void)view;
    (void)utf8;
}

static void dv_paste(CtPaneView *view, const char *utf8)
{
    (void)view;
    (void)utf8;
}

static void dv_mouse(CtPaneView *view, CtMouseAction action, int button,
                     int x, int y, uint8_t mods, int clicks)
{
    (void)view;
    (void)action;
    (void)button;
    (void)x;
    (void)y;
    (void)mods;
    (void)clicks;
}

static void dv_scroll(CtPaneView *view, int lines, int x, int y)
{
    (void)view;
    (void)lines;
    (void)x;
    (void)y;
}

static bool dv_cursor_info(CtPaneView *view, int *row, int *col, int *style,
                           bool *visible)
{
    (void)view;
    (void)row;
    (void)col;
    (void)style;
    if (visible)
        *visible = false;
    return false;
}

static char *dv_selection(CtPaneView *view)
{
    (void)view;
    return NULL;
}

static const char *dv_title(CtPaneView *view)
{
    (void)view;
    return k_dummy_title;
}

static int dv_fd(CtPaneView *view)
{
    (void)view;
    return -1;
}

static void dv_pump(CtPaneView *view)
{
    (void)view;
}

static void dv_flush(CtPaneView *view)
{
    (void)view;
}

static bool dv_dead(CtPaneView *view)
{
    (void)view;
    return false;
}

static const CtViewVtbl k_dummy_vtbl = {
    .type = "dummy",
    .destroy = dv_destroy,
    .layout = dv_layout,
    .render = dv_render,
    .key = dv_key,
    .text = dv_text,
    .paste = dv_paste,
    .mouse = dv_mouse,
    .scroll = dv_scroll,
    .cursor_info = dv_cursor_info,
    .selection = dv_selection,
    .title = dv_title,
    .fd = dv_fd,
    .pump = dv_pump,
    .flush = dv_flush,
    .dead = dv_dead,
};

CtPaneView *ct_view_dummy_new(CtViewHost *host, const char *arg,
                              const CtConfig *cfg, char *err, size_t errsz)
{
    (void)arg;
    (void)cfg;
    DummyView *v = calloc(1, sizeof *v);
    CtPaneView *view = calloc(1, sizeof *view);
    if (!v || !view) {
        free(v);
        free(view);
        snprintf(err, errsz, "out of memory");
        return NULL;
    }
    v->host = host;
    view->vt = &k_dummy_vtbl;
    view->impl = v;
    view->host = host;
    return view;
}
