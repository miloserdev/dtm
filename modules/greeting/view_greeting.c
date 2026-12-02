#include "dtm/pane.h"

#include "dtm/anim_gif.h"

#include <xkbcommon/xkbcommon-keysyms.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Greeting pane: animated ASCII art shown at startup until the first input
 * replaces it with a terminal. Art comes from greeting_art (.aascii, see
 * tools/gif2aascii.c) and is resampled to fill the pane. */

typedef struct {
    uint32_t cp;
    DtmColor color;
} ACell;

typedef struct {
    DtmViewHost *host;
    DtmRect content;
    int cw, ch;
    double t0;
    DtmGifAnim *gif;
    uint64_t tag_base;
    ACell **frames;
    int nframes;
    int art_w, art_h;
    float art_fps;
    bool mono; /* v1 file: tint with the vaporwave gradient */
    bool busy;
} GreetView;

#define MAX_PAL 54

static DtmColor lerp_color(DtmColor a, DtmColor b, float t)
{
    t = dtm_clampf(t, 0.0f, 1.0f);
    return (DtmColor){
        (uint8_t)((float)a.r + ((float)b.r - (float)a.r) * t),
        (uint8_t)((float)a.g + ((float)b.g - (float)a.g) * t),
        (uint8_t)((float)a.b + ((float)b.b - (float)a.b) * t),
        255};
}

static void glyph(GreetView *v, DtmScene *scene, float x, float y, uint32_t cp,
                  DtmColor c, bool bold, float glow)
{
    DtmRect r = {x, y, (float)v->cw, (float)v->ch};
    dtm_scene_glyph(scene, r, cp, c, bold, false, glow, NULL);
}

static void draw_string(GreetView *v, DtmScene *scene, float x, float y,
                        const char *s, DtmColor c, bool bold)
{
    int len = (int)strlen(s);
    int off = 0;
    while (off < len) {
        uint32_t cp;
        int adv = dtm_utf8_decode(s + off, len - off, &cp);
        if (adv <= 0)
            break;
        off += adv;
        glyph(v, scene, x, y, cp, c, bold, 0.0f);
        x += (float)v->cw;
    }
}

/* ------------------------------------------------- .aascii frame file */
/* v2 header: aascii 2 / width / height / frames / fps / palette rrggbb...
 * Data: rows of cells; a cell is a color-index char ('0'..'9','a'..'v',
 * 'A'..'V') followed by one glyph. v1: plain glyph rows, monochrome. */

static int pal_index(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'z')
        return 10 + c - 'a';
    if (c >= 'A' && c <= 'Z')
        return 36 + c - 'A';
    return -1;
}

static bool parse_aascii(GreetView *v, const char *buf)
{
    const char *p = buf;
    char line[1024];
    int ver = 0;
    long w = 0, h = 0, n = 0;
    float fps = 0.0f;
    DtmColor pal[MAX_PAL];
    int pal_n = 0;
    bool first = true, header_done = false;
    while (p && *p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        if (len == 0) {
            p = nl ? nl + 1 : NULL;
            header_done = true;
            break;
        }
        if (len >= sizeof line)
            len = sizeof line - 1;
        memcpy(line, p, len);
        line[len] = '\0';
        if (first) {
            if (sscanf(line, "aascii %d", &ver) != 1 ||
                (ver != 1 && ver != 2))
                return false;
            first = false;
        } else if (strncmp(line, "palette", 7) == 0) {
            char *sp = line + 7;
            char *tok;
            while ((tok = strtok(sp, " \t")) && pal_n < MAX_PAL) {
                unsigned rgb = 0;
                if (sscanf(tok, "%6x", &rgb) == 1)
                    pal[pal_n++] = DTM_RGB((rgb >> 16) & 0xff,
                                          (rgb >> 8) & 0xff, rgb & 0xff);
                sp = NULL;
            }
        } else {
            unsigned long u = 0;
            float f = 0.0f;
            if (sscanf(line, "width %lu", &u) == 1)
                w = (long)u;
            else if (sscanf(line, "height %lu", &u) == 1)
                h = (long)u;
            else if (sscanf(line, "frames %lu", &u) == 1)
                n = (long)u;
            else if (sscanf(line, "fps %f", &f) == 1)
                fps = f;
        }
        p = nl ? nl + 1 : NULL;
    }
    if (!header_done || w <= 0 || h <= 0 || n <= 0 || n > 100000 ||
        w > 4096 || h > 4096 || fps <= 0.0f)
        return false;

    v->frames = calloc((size_t)n, sizeof *v->frames);
    if (!v->frames)
        return false;
    v->mono = ver == 1 || pal_n == 0;
    const size_t cells = (size_t)w * (size_t)h;
    for (long i = 0; i < n; i++) {
        ACell *f = calloc(cells, sizeof *f);
        if (!f)
            return false;
        v->frames[i] = f;
        for (long r = 0; r < h; r++) {
            for (long c = 0; c < w; c++) {
                if (!p || !*p) {
                    f[(size_t)r * w + c].cp = ' ';
                    continue;
                }
                int ci = -1;
                if (!v->mono && *p != '\n') {
                    ci = pal_index(*p);
                    if (ci >= 0)
                        p++;
                }
                uint32_t cp = ' ';
                int adv = dtm_utf8_decode(p, strlen(p), &cp);
                if (adv > 0)
                    p += adv;
                else
                    p++;
                if (cp == '\n') {
                    cp = ' ';
                } else if (cp == '\r') {
                    cp = ' ';
                }
                ACell *cell = &f[(size_t)r * w + c];
                cell->cp = cp;
                if (!v->mono) {
                    if (ci < 0)
                        ci = 0;
                    if (ci >= pal_n)
                        ci = pal_n - 1;
                    cell->color = pal[ci];
                }
            }
            if (p && *p == '\n')
                p++;
        }
    }
    v->nframes = (int)n;
    v->art_w = (int)w;
    v->art_h = (int)h;
    v->art_fps = fps;
    return true;
}

static void free_art(GreetView *v)
{
    if (v->frames) {
        for (int i = 0; i < v->nframes; i++)
            free(v->frames[i]);
        free(v->frames);
    }
    v->frames = NULL;
    v->nframes = 0;
}

static void load_art(GreetView *v, const DtmConfig *cfg)
{
    const char *path = cfg ? cfg->greeting_art : NULL;
    bool explicit_path = path && *path;
    if (!explicit_path)
        path = "assets/greeting.aascii";
    FILE *f = fopen(path, "rb");
    if (!f) {
        if (explicit_path)
            DTM_WARN("greeting: cannot open %s", path);
        return;
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > (64 << 20)) {
        fclose(f);
        DTM_WARN("greeting: %s is empty or too large", path);
        return;
    }
    char *buf = malloc((size_t)n + 1);
    if (!buf) {
        fclose(f);
        return;
    }
    size_t got = fread(buf, 1, (size_t)n, f);
    fclose(f);
    buf[got] = '\0';
    if (!parse_aascii(v, buf)) {
        DTM_WARN("greeting: %s is not a valid .aascii file", path);
        free_art(v);
    }
    free(buf);
}

static void draw_frames(GreetView *v, DtmScene *scene, const DtmConfig *cfg,
                        double elapsed)
{
    (void)cfg;
    float fps = v->art_fps > 0.0f ? v->art_fps : 10.0f;
    int idx = (int)(elapsed * (double)fps) % v->nframes;
    const ACell *src = v->frames[idx];

    float cw = (float)v->cw, ch = (float)v->ch;
    int cols = (int)(v->content.w / cw);
    int rows = (int)(v->content.h / ch);
    if (cols < 1 || rows < 1)
        return;
    DtmColor top = DTM_RGB(185, 103, 255);
    DtmColor bot = DTM_RGB(255, 113, 206);

    for (int dy = 0; dy < rows; dy++) {
        int sy = dy * v->art_h / rows;
        if (sy >= v->art_h)
            sy = v->art_h - 1;
        float y = v->content.y + (float)dy * ch;
        for (int dx = 0; dx < cols; dx++) {
            int sx = dx * v->art_w / cols;
            if (sx >= v->art_w)
                sx = v->art_w - 1;
            const ACell *c = &src[(size_t)sy * v->art_w + sx];
            if (c->cp == ' ' || c->cp == 0)
                continue;
            DtmColor col = v->mono
                              ? lerp_color(top, bot, (float)dy / (float)rows)
                              : c->color;
            glyph(v, scene, v->content.x + (float)dx * cw, y, c->cp, col,
                  false, v->mono ? 0.15f : 0.0f);
        }
    }
}

static void draw_gif(GreetView *v, DtmScene *scene, double elapsed)
{
    int n = dtm_gif_frames(v->gif);
    if (n <= 0)
        return;
    long total = 0;
    for (int i = 0; i < n; i++)
        total += dtm_gif_delay_ms(v->gif, i);
    if (total <= 0)
        total = 1;
    long pos = (long)(elapsed * 1000.0) % total;
    int idx = 0;
    long acc = 0;
    for (int i = 0; i < n; i++) {
        acc += dtm_gif_delay_ms(v->gif, i);
        if (pos < acc) {
            idx = i;
            break;
        }
    }
    const uint8_t *rgba = dtm_gif_frame(v->gif, idx);
    int iw = dtm_gif_width(v->gif), ih = dtm_gif_height(v->gif);
    if (!rgba || iw <= 0 || ih <= 0)
        return;
    float scale = v->content.w / (float)iw;
    float sy = v->content.h / (float)ih;
    if (sy < scale)
        scale = sy;
    float dw = (float)iw * scale, dh = (float)ih * scale;
    DtmRect r = {v->content.x + (v->content.w - dw) * 0.5f,
                v->content.y + (v->content.h - dh) * 0.5f, dw, dh};
    dtm_scene_image(scene, r, rgba, iw, ih,
                    v->tag_base + (uint64_t)idx);
}

/* ----------------------------------------------------------------- view */

static void dismiss(GreetView *v)
{
    if (v->busy || !v->host->replace)
        return;
    v->busy = true;
    DTM_LOG("greeting: dismissed");
    v->host->replace(v->host->user, "terminal");
}

static void gv_destroy(DtmPaneView *view)
{
    GreetView *v = view->impl;
    if (!v)
        return;
    dtm_gif_free(v->gif);
    free_art(v);
    free(v);
    free(view);
}

static void gv_layout(DtmPaneView *view, DtmRect content, int cell_w,
                      int cell_h)
{
    GreetView *v = view->impl;
    v->content = content;
    v->cw = cell_w > 0 ? cell_w : 1;
    v->ch = cell_h > 0 ? cell_h : 1;
}

static void gv_render(DtmPaneView *view, DtmScene *scene, const DtmConfig *cfg,
                      bool focused)
{
    (void)focused;
    GreetView *v = view->impl;
    double elapsed = dtm_now_sec() - v->t0;
    dtm_scene_clip(scene, v->content);
    if (v->gif)
        draw_gif(v, scene, elapsed);
    else if (v->nframes > 0)
        draw_frames(v, scene, cfg, elapsed);

    const char *hint = "press any key";
    float hw = (float)strlen(hint) * (float)v->cw;
    DtmColor dim = DTM_RGB(122, 126, 158);
    draw_string(v, scene,
                v->content.x + (v->content.w - hw) * 0.5f,
                v->content.y + v->content.h - (float)v->ch * 3.0f, hint, dim,
                false);
    dtm_scene_clip(scene, (DtmRect){0.0f, 0.0f, (float)scene->width,
                                  (float)scene->height});
}

static bool gv_key(DtmPaneView *view, uint32_t keysym, uint8_t mods,
                   bool pressed, bool repeat)
{
    (void)mods;
    (void)repeat;
    GreetView *v = view->impl;
    if (pressed) {
        /* lone modifier presses must not dismiss (IME/WM noise) */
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
        dismiss(v);
    }
    return true; /* swallow the dismissing and released keys */
}

static void gv_text(DtmPaneView *view, const char *utf8)
{
    (void)utf8;
    dismiss(view->impl);
}

static void gv_paste(DtmPaneView *view, const char *utf8)
{
    (void)utf8;
    dismiss(view->impl);
}

static void gv_mouse(DtmPaneView *view, DtmMouseAction action, int button,
                     int x, int y, uint8_t mods, int clicks)
{
    (void)button;
    (void)x;
    (void)y;
    (void)mods;
    (void)clicks;
    if (action == DTM_MOUSE_PRESS)
        dismiss(view->impl);
}

static void gv_scroll(DtmPaneView *view, int lines, int x, int y)
{
    (void)lines;
    (void)x;
    (void)y;
    dismiss(view->impl);
}

static const DtmViewVtbl k_greeting_vtbl = {
    .type = "greeting",
    .destroy = gv_destroy,
    .layout = gv_layout,
    .render = gv_render,
    .key = gv_key,
    .text = gv_text,
    .paste = gv_paste,
    .mouse = gv_mouse,
    .scroll = gv_scroll,
    .animated = true,
};

DtmPaneView *dtm_view_greeting_new(DtmViewHost *host, const char *arg,
                                 const DtmConfig *cfg, char *err,
                                 size_t errsz)
{
    (void)arg;
    GreetView *v = calloc(1, sizeof *v);
    DtmPaneView *view = calloc(1, sizeof *view);
    if (!v || !view) {
        free(v);
        free(view);
        snprintf(err, errsz, "out of memory");
        return NULL;
    }
    v->host = host;
    v->t0 = dtm_now_sec();
    v->tag_base = dtm_scene_tag_base();
    view->vt = &k_greeting_vtbl;
    view->impl = v;
    view->host = host;

    bool explicit_gif = cfg && cfg->greeting_gif[0];
    bool explicit_art = cfg && cfg->greeting_art[0];
    if (!explicit_gif && explicit_art) {
        /* legacy config: explicit .aascii wins over the implicit gif */
        load_art(v, cfg);
        if (v->nframes > 0)
            DTM_LOG("greeting: .aascii support is deprecated; "
                   "use greeting_gif");
    } else {
        const char *gifpath = explicit_gif ? cfg->greeting_gif
                                           : "assets/greeting.gif";
        char gerr[160] = {0};
        v->gif = dtm_gif_load(gifpath, gerr, sizeof gerr);
        if (v->gif)
            DTM_LOG("greeting: gif '%s' %dx%d, %d frame(s)", gifpath,
                   dtm_gif_width(v->gif), dtm_gif_height(v->gif),
                   dtm_gif_frames(v->gif));
        else if (explicit_gif)
            DTM_WARN("greeting: cannot load %s: %s", gifpath,
                    gerr[0] ? gerr : "error");
    }
    return view;
}
