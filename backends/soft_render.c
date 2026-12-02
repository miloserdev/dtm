#include "soft_render.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static inline uint32_t blend_rgb(uint32_t dst, uint8_t r, uint8_t g, uint8_t b,
                                 uint8_t a)
{
    if (a == 0)
        return dst;
    if (a == 255)
        return ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
    uint32_t ia = 255u - a;
    uint32_t dr = (dst >> 16) & 0xFF, dg = (dst >> 8) & 0xFF, db = dst & 0xFF;
    dr = ((uint32_t)r * a + dr * ia + 127) / 255;
    dg = ((uint32_t)g * a + dg * ia + 127) / 255;
    db = ((uint32_t)b * a + db * ia + 127) / 255;
    return (dr << 16) | (dg << 8) | db;
}

static int clip_x0, clip_y0, clip_x1, clip_y1;

static void set_clip(DtmSoftRenderer *r, int x0, int y0, int x1, int y1)
{
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > r->w) x1 = r->w;
    if (y1 > r->h) y1 = r->h;
    clip_x0 = x0;
    clip_y0 = y0;
    clip_x1 = x1;
    clip_y1 = y1;
}

static void fill_rect(DtmSoftRenderer *r, DtmRect rc, DtmColor c)
{
    if (c.a == 0)
        return;
    int x0 = (int)floorf(rc.x);
    int y0 = (int)floorf(rc.y);
    int x1 = (int)ceilf(rc.x + rc.w);
    int y1 = (int)ceilf(rc.y + rc.h);
    if (x0 < clip_x0) x0 = clip_x0;
    if (y0 < clip_y0) y0 = clip_y0;
    if (x1 > clip_x1) x1 = clip_x1;
    if (y1 > clip_y1) y1 = clip_y1;
    if (x1 <= x0 || y1 <= y0)
        return;

    uint32_t rgb = ((uint32_t)c.r << 16) | ((uint32_t)c.g << 8) | c.b;
    for (int y = y0; y < y1; y++) {
        uint32_t *row = r->canvas + (size_t)y * (size_t)r->w;
        if (c.a == 255) {
            for (int x = x0; x < x1; x++)
                row[x] = rgb;
        } else {
            for (int x = x0; x < x1; x++)
                row[x] = blend_rgb(row[x], c.r, c.g, c.b, c.a);
        }
    }
}

static void draw_glyph(DtmSoftRenderer *r, DtmFont *font, const DtmFontMetrics *m, DtmRect rc,
                       uint32_t cp, DtmColor color, bool bold, bool italic)
{
    if (!font)
        return;
    const DtmGlyph *g = dtm_font_glyph(font, cp, bold, italic);
    if (!g || !g->bitmap || g->w <= 0 || g->h <= 0)
        return;
    int gx = (int)floorf(rc.x + (rc.w - (float)g->advance) * 0.5f +
                         (float)g->bearing_x);
    int gy = (int)floorf(rc.y + (float)m->baseline - (float)g->bearing_y);

    for (int y = 0; y < g->h; y++) {
        int py = gy + y;
        if (py < clip_y0 || py >= clip_y1)
            continue;
        uint32_t *row = r->canvas + (size_t)py * (size_t)r->w;
        const uint8_t *src = g->bitmap + (size_t)y * (size_t)g->w;
        for (int x = 0; x < g->w; x++) {
            int px = gx + x;
            if (px < clip_x0 || px >= clip_x1)
                continue;
            uint32_t a = ((uint32_t)src[x] * color.a + 127) / 255;
            if (a)
                row[px] = blend_rgb(row[px], color.r, color.g, color.b,
                                    (uint8_t)a);
        }
    }
}

static void draw_image(DtmSoftRenderer *r, const DtmDrawCmd *c)
{
    if (!c->rgba || c->img_w <= 0 || c->img_h <= 0 ||
        c->rect.w < 1.0f || c->rect.h < 1.0f)
        return;
    int x0 = (int)floorf(c->rect.x);
    int y0 = (int)floorf(c->rect.y);
    int x1 = (int)ceilf(c->rect.x + c->rect.w);
    int y1 = (int)ceilf(c->rect.y + c->rect.h);
    if (x0 < clip_x0) x0 = clip_x0;
    if (y0 < clip_y0) y0 = clip_y0;
    if (x1 > clip_x1) x1 = clip_x1;
    if (y1 > clip_y1) y1 = clip_y1;
    if (x1 <= x0 || y1 <= y0)
        return;

    float sxr = (float)c->img_w / c->rect.w;
    float syr = (float)c->img_h / c->rect.h;
    for (int y = y0; y < y1; y++) {
        int sy = (int)(((float)y - c->rect.y) * syr);
        if (sy < 0) sy = 0;
        if (sy >= c->img_h) sy = c->img_h - 1;
        const uint8_t *src = c->rgba + (size_t)sy * (size_t)c->img_w * 4;
        uint32_t *row = r->canvas + (size_t)y * (size_t)r->w;
        for (int x = x0; x < x1; x++) {
            int sx = (int)(((float)x - c->rect.x) * sxr);
            if (sx < 0) sx = 0;
            if (sx >= c->img_w) sx = c->img_w - 1;
            const uint8_t *p = src + (size_t)sx * 4;
            if (p[3])
                row[x] = blend_rgb(row[x], p[0], p[1], p[2], p[3]);
        }
    }
}

void dtm_soft_render(DtmSoftRenderer *r, DtmFont *font, const DtmScene *scene)
{
    uint8_t ca = scene->clear.a;
    uint32_t base = ((uint32_t)(scene->clear.r * ca / 255) << 16) |
                    ((uint32_t)(scene->clear.g * ca / 255) << 8) |
                    (uint32_t)(scene->clear.b * ca / 255);
    size_t total = (size_t)r->w * (size_t)r->h;
    for (size_t i = 0; i < total; i++)
        r->canvas[i] = base;

    set_clip(r, 0, 0, r->w, r->h);

    for (int i = 0; i < scene->len; i++) {
        const DtmDrawCmd *c = &scene->cmds[i];
        switch (c->type) {
        case DTM_DRAW_CLIP:
            set_clip(r, (int)floorf(c->rect.x), (int)floorf(c->rect.y),
                     (int)ceilf(c->rect.x + c->rect.w),
                     (int)ceilf(c->rect.y + c->rect.h));
            break;
        case DTM_DRAW_RECT:
            fill_rect(r, c->rect, c->color);
            break;
        case DTM_DRAW_GLYPH: {
            DtmFont *gf = c->font ? (DtmFont *)c->font : font;
            const DtmFontMetrics *m = gf ? dtm_font_metrics(gf) : NULL;
            if (m)
                draw_glyph(r, gf, m, c->rect, c->cp, c->color,
                           c->bold, c->italic);
            break;
        }
        case DTM_DRAW_IMAGE:
            draw_image(r, c);
            break;
        }
    }

    set_clip(r, 0, 0, r->w, r->h);
    if (r->have_mouse) {
        int x = r->mx, y = r->my;
        for (int i = 0; i < 11; i++) {
            int len = i < 6 ? i + 1 : 11 - i;
            for (int j = 0; j < len; j++) {
                int px = x + j, py = y + i;
                if (px >= 0 && px < r->w && py >= 0 && py < r->h)
                    r->canvas[(size_t)py * (size_t)r->w + (size_t)px] = 0xFFFFFF;
            }
        }
    }
}

