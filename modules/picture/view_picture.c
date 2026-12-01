#include "cterm/pane.h"

#include <png.h>
#include <xkbcommon/xkbcommon-keysyms.h>

typedef struct {
    CtViewHost *host;
    uint8_t *rgba;
    int w, h;
    uint64_t tag;
    CtRect content;
    float zoom;
    float panx, pany;
    bool dragging;
    int last_x, last_y;
    int cell_w, cell_h;
    char path[512];
    char title[256];
} ImageView;

static uint64_t g_image_tag;

static bool load_png(const char *path, uint8_t **out, int *w, int *h,
                     char *err, size_t errsz)
{
    png_image image;
    memset(&image, 0, sizeof image);
    image.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_file(&image, path)) {
        snprintf(err, errsz, "cannot read %s: %s", path, image.message);
        return false;
    }
    image.format = PNG_FORMAT_RGBA;
    size_t size = PNG_IMAGE_SIZE(image);
    uint8_t *buf = malloc(size);
    if (!buf) {
        png_image_free(&image);
        snprintf(err, errsz, "out of memory");
        return false;
    }
    if (!png_image_finish_read(&image, NULL, buf, 0, NULL)) {
        snprintf(err, errsz, "cannot decode %s: %s", path, image.message);
        free(buf);
        png_image_free(&image);
        return false;
    }
    *out = buf;
    *w = (int)image.width;
    *h = (int)image.height;
    png_image_free(&image);
    return true;
}

static void iv_geometry(ImageView *v, float *x, float *y, float *dw,
                        float *dh)
{
    float cw = v->content.w, ch = v->content.h;
    if (v->w <= 0 || v->h <= 0 || cw <= 0.0f || ch <= 0.0f) {
        *x = v->content.x;
        *y = v->content.y;
        *dw = *dh = 0.0f;
        return;
    }
    float fit = fminf(cw / (float)v->w, ch / (float)v->h);
    float scale = fit * v->zoom;
    *dw = (float)v->w * scale;
    *dh = (float)v->h * scale;
    *x = v->content.x + (cw - *dw) * 0.5f + v->panx;
    *y = v->content.y + (ch - *dh) * 0.5f + v->pany;
}

static void iv_clamp(ImageView *v)
{
    float x, y, dw, dh;
    iv_geometry(v, &x, &y, &dw, &dh);
    float maxx = (v->content.w + dw) * 0.5f;
    float maxy = (v->content.h + dh) * 0.5f;
    if (maxx < 20.0f) maxx = 20.0f;
    if (maxy < 20.0f) maxy = 20.0f;
    v->panx = ct_clampf(v->panx, -maxx, maxx);
    v->pany = ct_clampf(v->pany, -maxy, maxy);
}

static void iv_destroy(CtPaneView *view)
{
    ImageView *v = view->impl;
    if (!v)
        return;
    free(v->rgba);
    free(v);
    free(view);
}

static void iv_layout(CtPaneView *view, CtRect content, int cell_w,
                      int cell_h)
{
    ImageView *v = view->impl;
    v->content = content;
    v->cell_w = cell_w;
    v->cell_h = cell_h;
    iv_clamp(v);
}

static void draw_placeholder(ImageView *v, CtScene *scene,
                             const CtConfig *cfg, const char *text)
{
    if (v->cell_w <= 0 || v->cell_h <= 0)
        return;
    int len = (int)strlen(text);
    float width = (float)(len * v->cell_w);
    float x = v->content.x + (v->content.w - width) * 0.5f;
    float y = v->content.y + (v->content.h - (float)v->cell_h) * 0.5f;
    CtColor col = ct_color_alpha(cfg->fg, 0.45f);
    for (int i = 0; i < len; i++)
        if (text[i] != ' ')
            ct_scene_glyph(scene,
                           (CtRect){x + (float)(i * v->cell_w), y,
                                    (float)v->cell_w, (float)v->cell_h},
                           (uint8_t)text[i], col, false, false, 0.0f, NULL);
}

static void iv_render(CtPaneView *view, CtScene *scene, const CtConfig *cfg,
                      bool focused)
{
    (void)focused;
    ImageView *v = view->impl;
    ct_scene_clip(scene, v->content);
    ct_scene_rect(scene, v->content, ct_color_alpha(cfg->tabbar_bg, 0.65f));
    float x, y, dw, dh;
    iv_geometry(v, &x, &y, &dw, &dh);
    if (v->rgba && dw > 0.0f && dh > 0.0f) {
        ct_scene_image(scene, (CtRect){x, y, dw, dh}, v->rgba, v->w, v->h,
                       v->tag);
    } else {
        draw_placeholder(v, scene, cfg, "picture");
    }
    ct_scene_clip(scene, (CtRect){0.0f, 0.0f, (float)scene->width,
                                  (float)scene->height});
}

static bool iv_key(CtPaneView *view, uint32_t keysym, uint8_t mods,
                   bool pressed, bool repeat)
{
    (void)mods;
    (void)repeat;
    ImageView *v = view->impl;
    if (!pressed)
        return false;
    switch (keysym) {
    case XKB_KEY_plus:
    case XKB_KEY_equal:
    case XKB_KEY_KP_Add:
        v->zoom = ct_clampf(v->zoom * 1.15f, 0.1f, 20.0f);
        iv_clamp(v);
        break;
    case XKB_KEY_minus:
    case XKB_KEY_KP_Subtract:
        v->zoom = ct_clampf(v->zoom / 1.15f, 0.1f, 20.0f);
        iv_clamp(v);
        break;
    case XKB_KEY_0:
    case XKB_KEY_f:
        v->zoom = 1.0f;
        v->panx = v->pany = 0.0f;
        break;
    case XKB_KEY_Left: v->panx += 40.0f; iv_clamp(v); break;
    case XKB_KEY_Right: v->panx -= 40.0f; iv_clamp(v); break;
    case XKB_KEY_Up: v->pany += 40.0f; iv_clamp(v); break;
    case XKB_KEY_Down: v->pany -= 40.0f; iv_clamp(v); break;
    default:
        return false;
    }
    if (v->host->redraw)
        v->host->redraw(v->host->user);
    return true;
}

static void iv_text(CtPaneView *view, const char *utf8)
{
    (void)view;
    (void)utf8;
}

static void iv_paste(CtPaneView *view, const char *utf8)
{
    (void)view;
    (void)utf8;
}

static void iv_mouse(CtPaneView *view, CtMouseAction action, int button,
                     int x, int y, uint8_t mods, int clicks)
{
    (void)mods;
    (void)clicks;
    ImageView *v = view->impl;
    if (button != 1 && action != CT_MOUSE_MOVE)
        return;
    if (action == CT_MOUSE_PRESS) {
        v->dragging = true;
        v->last_x = x;
        v->last_y = y;
    } else if (action == CT_MOUSE_RELEASE) {
        v->dragging = false;
    } else if (action == CT_MOUSE_MOVE && v->dragging) {
        v->panx += (float)(x - v->last_x);
        v->pany += (float)(y - v->last_y);
        v->last_x = x;
        v->last_y = y;
        iv_clamp(v);
        if (v->host->redraw)
            v->host->redraw(v->host->user);
    }
}

static void iv_scroll(CtPaneView *view, int lines, int x, int y)
{
    (void)x;
    (void)y;
    ImageView *v = view->impl;
    float factor = lines > 0 ? 1.12f : 0.89f;
    v->zoom = ct_clampf(v->zoom * factor, 0.1f, 20.0f);
    iv_clamp(v);
    if (v->host->redraw)
        v->host->redraw(v->host->user);
}

static bool iv_cursor_info(CtPaneView *view, int *row, int *col, int *style,
                           bool *visible)
{
    (void)view;
    (void)row;
    (void)col;
    (void)style;
    *visible = false;
    return false;
}

static char *iv_selection(CtPaneView *view)
{
    (void)view;
    return NULL;
}

static const char *iv_title(CtPaneView *view)
{
    ImageView *v = view->impl;
    return v->title;
}

static int iv_fd(CtPaneView *view)
{
    (void)view;
    return -1;
}

static void iv_pump(CtPaneView *view)
{
    (void)view;
}

static void iv_flush(CtPaneView *view)
{
    (void)view;
}

static bool iv_dead(CtPaneView *view)
{
    (void)view;
    return false;
}

static const CtViewVtbl k_picture_vtbl = {
    .type = "picture",
    .destroy = iv_destroy,
    .layout = iv_layout,
    .render = iv_render,
    .key = iv_key,
    .text = iv_text,
    .paste = iv_paste,
    .mouse = iv_mouse,
    .scroll = iv_scroll,
    .cursor_info = iv_cursor_info,
    .selection = iv_selection,
    .title = iv_title,
    .fd = iv_fd,
    .pump = iv_pump,
    .flush = iv_flush,
    .dead = iv_dead,
};

CtPaneView *ct_view_picture_new(CtViewHost *host, const char *arg,
                                const CtConfig *cfg, char *err, size_t errsz)
{
    (void)cfg;
    ImageView *v = calloc(1, sizeof *v);
    CtPaneView *view = calloc(1, sizeof *view);
    if (!v || !view) {
        free(v);
        free(view);
        snprintf(err, errsz, "out of memory");
        return NULL;
    }
    v->zoom = 1.0f;
    v->host = host;
    if (arg && *arg) {
        if (!load_png(arg, &v->rgba, &v->w, &v->h, err, errsz)) {
            free(v);
            free(view);
            return NULL;
        }
        v->tag = ++g_image_tag;
        snprintf(v->path, sizeof v->path, "%s", arg);
        const char *base = strrchr(arg, '/');
        base = base ? base + 1 : arg;
        snprintf(v->title, sizeof v->title, "%s", base);
    } else {
        snprintf(v->title, sizeof v->title, "picture");
    }

    view->vt = &k_picture_vtbl;
    view->impl = v;
    view->host = host;
    return view;
}
