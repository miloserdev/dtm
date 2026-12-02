#include "cterm/pane.h"

#include <xkbcommon/xkbcommon-keysyms.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Greeting pane: a native animated ASCII scene shown at startup until the
 * first input replaces it with a terminal. Either the built-in vaporwave
 * sun or frames loaded from greeting_art (separated by "---" lines). */

typedef struct {
    CtViewHost *host;
    CtRect content;
    int cw, ch;
    double t0;
    char **frames;
    int nframes;
    int art_w, art_h;
    float art_fps;
    bool busy;
} GreetView;

static uint32_t hash_xy(int x, int y)
{
    uint32_t h = (uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u;
    h ^= h >> 13;
    h *= 0x5bd1e995u;
    return h ^ (h >> 15);
}

static CtColor lerp_color(CtColor a, CtColor b, float t)
{
    t = ct_clampf(t, 0.0f, 1.0f);
    return (CtColor){
        (uint8_t)((float)a.r + ((float)b.r - (float)a.r) * t),
        (uint8_t)((float)a.g + ((float)b.g - (float)a.g) * t),
        (uint8_t)((float)a.b + ((float)b.b - (float)a.b) * t),
        255};
}

static CtColor color_scale(CtColor c, float k)
{
    return (CtColor){(uint8_t)ct_clampf((float)c.r * k, 0, 255),
                     (uint8_t)ct_clampf((float)c.g * k, 0, 255),
                     (uint8_t)ct_clampf((float)c.b * k, 0, 255), c.a};
}

static void glyph(GreetView *v, CtScene *scene, float x, float y, uint32_t cp,
                  CtColor c, bool bold, float glow)
{
    CtRect r = {x, y, (float)v->cw, (float)v->ch};
    ct_scene_glyph(scene, r, cp, c, bold, false, glow, NULL);
}

static void draw_string(GreetView *v, CtScene *scene, float x, float y,
                        const char *s, CtColor c, bool bold)
{
    int len = (int)strlen(s);
    int off = 0;
    while (off < len) {
        uint32_t cp;
        int adv = ct_utf8_decode(s + off, len - off, &cp);
        if (adv <= 0)
            break;
        off += adv;
        glyph(v, scene, x, y, cp, c, bold, 0.0f);
        x += (float)v->cw;
    }
}

/* ------------------------------------------------- .aascii frame file */
/* Format (see tools/gif2aascii.c):
 *   aascii 1 / width W / height H / frames N / fps F / blank line / data */

static bool parse_aascii(GreetView *v, const char *buf)
{
    const char *p = buf;
    char line[256];
    int ver = 0;
    long w = 0, h = 0, n = 0;
    float fps = 0.0f;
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
            if (sscanf(line, "aascii %d", &ver) != 1 || ver != 1)
                return false;
            first = false;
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
    if (!header_done || w <= 0 || h <= 0 || n <= 0 || n > 100000 || fps <= 0.0f)
        return false;

    v->frames = calloc((size_t)n, sizeof *v->frames);
    if (!v->frames)
        return false;
    for (long i = 0; i < n; i++) {
        size_t cap = 0;
        for (long r = 0; r < h; r++) {
            const char *nl = p ? strchr(p, '\n') : NULL;
            size_t len = nl ? (size_t)(nl - p) : (p ? strlen(p) : 0);
            cap += len + 1;
        }
        char *f = malloc(cap + 1);
        if (!f)
            return false;
        size_t off = 0;
        for (long r = 0; r < h; r++) {
            const char *nl = p ? strchr(p, '\n') : NULL;
            size_t len = nl ? (size_t)(nl - p) : (p ? strlen(p) : 0);
            if (len > 0 && p) {
                memcpy(f + off, p, len);
                off += len;
            }
            f[off++] = '\n';
            p = nl ? nl + 1 : NULL;
        }
        f[off] = '\0';
        v->frames[i] = f;
    }
    v->nframes = (int)n;
    v->art_w = (int)w;
    v->art_h = (int)h;
    v->art_fps = fps;
    return true;
}

static void load_art(GreetView *v, const CtConfig *cfg)
{
    const char *path = cfg ? cfg->greeting_art : NULL;
    if (!path || !*path)
        return;
    FILE *f = fopen(path, "rb");
    if (!f) {
        CT_WARN("greeting: cannot open %s", path);
        return;
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > (64 << 20)) {
        fclose(f);
        CT_WARN("greeting: %s is empty or too large", path);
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
        CT_WARN("greeting: %s is not a valid .aascii file", path);
        for (int i = 0; i < v->nframes; i++)
            free(v->frames[i]);
        free(v->frames);
        v->frames = NULL;
        v->nframes = 0;
    }
    free(buf);
}

static void draw_frames(GreetView *v, CtScene *scene, const CtConfig *cfg,
                        double elapsed)
{
    (void)cfg;
    float fps = v->art_fps > 0.0f ? v->art_fps : 10.0f;
    int idx = (int)(elapsed * (double)fps) % v->nframes;
    const char *frame = v->frames[idx];

    size_t len = strlen(frame);
    int rows = 0, maxw = 0, w = 0;
    for (const char *p = frame; *p;) {
        uint32_t cp;
        int adv = ct_utf8_decode(p, len - (size_t)(p - frame), &cp);
        if (adv <= 0)
            break;
        p += adv;
        if (cp == '\n') {
            if (w > maxw)
                maxw = w;
            rows++;
            w = 0;
        } else {
            w++;
        }
    }
    if (rows < 1 || maxw < 1)
        return;

    float cw = (float)v->cw, ch = (float)v->ch;
    float ox = v->content.x + ((float)v->content.w - (float)maxw * cw) * 0.5f;
    float oy = v->content.y + ((float)v->content.h - (float)rows * ch) * 0.5f;
    CtColor top = CT_RGB(185, 103, 255);
    CtColor bot = CT_RGB(255, 113, 206);

    int row = 0;
    float x = ox;
    for (const char *p = frame; *p;) {
        uint32_t cp;
        int adv = ct_utf8_decode(p, len - (size_t)(p - frame), &cp);
        if (adv <= 0)
            break;
        p += adv;
        if (cp == '\n') {
            row++;
            x = ox;
            continue;
        }
        if (cp != ' ') {
            CtColor c = lerp_color(top, bot, (float)row / (float)rows);
            glyph(v, scene, x, oy + (float)row * ch, cp, c, false, 0.15f);
        }
        x += cw;
    }
}

/* --------------------------------------------------------- built-in sun */

static void draw_sun(GreetView *v, CtScene *scene, const CtConfig *cfg,
                     double elapsed)
{
    float cw = (float)v->cw, ch = (float)v->ch;
    if (cw < 2.0f || ch < 2.0f)
        return;
    int cols = (int)(v->content.w / cw);
    int rows = (int)(v->content.h / ch);
    if (cols < 24 || rows < 14)
        return;

    float speed = cfg && cfg->greeting_speed > 0.0f ? cfg->greeting_speed
                                                    : 10.0f;
    int phase = (int)(elapsed * (double)speed);

    float ox = v->content.x + (v->content.w - (float)cols * cw) * 0.5f;
    float oy = v->content.y + (v->content.h - (float)rows * ch) * 0.5f;
    float cx = (float)cols * 0.5f;
    float cy = (float)rows * 0.40f;
    float rx = (float)cols * 0.235f;
    float ry = (float)rows * 0.30f;
    float horizon = (float)rows * 0.80f;

    CtColor sun_top = CT_RGB(255, 113, 206);
    CtColor sun_bot = CT_RGB(185, 103, 255);
    CtColor star_c = CT_RGB(130, 225, 255);
    CtColor horizon_c = CT_RGB(1, 205, 254);

    for (int y = 0; y < rows; y++) {
        for (int x = 0; x < cols; x++) {
            float fx = ((float)x + 0.5f - cx) / rx;
            float fy = ((float)y + 0.5f - cy) / ry;
            float d = fx * fx + fy * fy;
            uint32_t cp = 0;
            CtColor c = {0, 0, 0, 255};
            bool bold = false;
            float glow = 0.0f;

            if (d <= 1.0f) {
                /* venetian-blind stripes scrolling down the lower half */
                if ((float)y > cy && ((y + phase) % 7) < 3)
                    continue;
                c = lerp_color(sun_top, sun_bot, (float)y / (float)rows);
                cp = d < 0.55f ? 0x2588u /* █ */ : 0x2593u /* ▓ */;
                bold = true;
                glow = 0.25f;
            } else if (y == (int)horizon) {
                cp = 0x2550u; /* ═ */
                c = horizon_c;
                glow = 0.15f;
            } else if ((float)y > horizon) {
                if (fabsf((float)x - cx) < rx * 0.75f &&
                    ((x * 3 + y + phase) % 13) < 2) {
                    cp = 0x2591u; /* ░ */
                    c = color_scale(horizon_c, 0.65f);
                }
            } else {
                uint32_t h = hash_xy(x, y);
                if (h % 89u == 0u) {
                    int tw = (int)(h >> 8) + (int)(elapsed * 6.0);
                    if (tw % 20 < 13) {
                        cp = (h & 1u) ? '*' : 0x00B7u;
                        c = color_scale(
                            star_c, 0.55f +
                                        0.45f *
                                            ((float)((h >> 3) % 32) / 32.0f));
                    }
                }
            }
            if (!cp)
                continue;
            glyph(v, scene, ox + (float)x * cw, oy + (float)y * ch, cp, c,
                  bold, glow);
        }
    }
}

/* ----------------------------------------------------------------- view */

static void dismiss(GreetView *v)
{
    if (v->busy || !v->host->replace)
        return;
    v->busy = true;
    CT_LOG("greeting: dismissed");
    v->host->replace(v->host->user, "terminal");
}

static void gv_destroy(CtPaneView *view)
{
    GreetView *v = view->impl;
    if (!v)
        return;
    for (int i = 0; i < v->nframes; i++)
        free(v->frames[i]);
    free(v->frames);
    free(v);
    free(view);
}

static void gv_layout(CtPaneView *view, CtRect content, int cell_w,
                      int cell_h)
{
    GreetView *v = view->impl;
    v->content = content;
    v->cw = cell_w > 0 ? cell_w : 1;
    v->ch = cell_h > 0 ? cell_h : 1;
}

static void gv_render(CtPaneView *view, CtScene *scene, const CtConfig *cfg,
                      bool focused)
{
    (void)focused;
    GreetView *v = view->impl;
    double elapsed = ct_now_sec() - v->t0;
    ct_scene_clip(scene, v->content);
    if (v->nframes > 0)
        draw_frames(v, scene, cfg, elapsed);
    else
        draw_sun(v, scene, cfg, elapsed);

    const char *hint = "press any key";
    float hw = (float)strlen(hint) * (float)v->cw;
    CtColor dim = CT_RGB(122, 126, 158);
    draw_string(v, scene,
                v->content.x + (v->content.w - hw) * 0.5f,
                v->content.y + v->content.h - (float)v->ch * 3.0f, hint, dim,
                false);
    ct_scene_clip(scene, (CtRect){0.0f, 0.0f, (float)scene->width,
                                  (float)scene->height});
}

static bool gv_key(CtPaneView *view, uint32_t keysym, uint8_t mods,
                   bool pressed, bool repeat)
{
    (void)keysym;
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

static void gv_text(CtPaneView *view, const char *utf8)
{
    (void)utf8;
    dismiss(view->impl);
}

static void gv_paste(CtPaneView *view, const char *utf8)
{
    (void)utf8;
    dismiss(view->impl);
}

static void gv_mouse(CtPaneView *view, CtMouseAction action, int button,
                     int x, int y, uint8_t mods, int clicks)
{
    (void)button;
    (void)x;
    (void)y;
    (void)mods;
    (void)clicks;
    if (action == CT_MOUSE_PRESS)
        dismiss(view->impl);
}

static void gv_scroll(CtPaneView *view, int lines, int x, int y)
{
    (void)lines;
    (void)x;
    (void)y;
    dismiss(view->impl);
}

static const CtViewVtbl k_greeting_vtbl = {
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

CtPaneView *ct_view_greeting_new(CtViewHost *host, const char *arg,
                                 const CtConfig *cfg, char *err,
                                 size_t errsz)
{
    (void)arg;
    GreetView *v = calloc(1, sizeof *v);
    CtPaneView *view = calloc(1, sizeof *view);
    if (!v || !view) {
        free(v);
        free(view);
        snprintf(err, errsz, "out of memory");
        return NULL;
    }
    v->host = host;
    v->t0 = ct_now_sec();
    view->vt = &k_greeting_vtbl;
    view->impl = v;
    view->host = host;
    load_art(v, cfg);
    CT_LOG("greeting view: %s, %d frame(s)",
           v->nframes > 0 && cfg && cfg->greeting_art[0] ? cfg->greeting_art
                                                         : "builtin vaporwave",
           v->nframes);
    return view;
}
