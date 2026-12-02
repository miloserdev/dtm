#include "dtm/scene.h"

#include <stdatomic.h>

void dtm_scene_init(DtmScene *s)
{
    memset(s, 0, sizeof *s);
}

void dtm_scene_free(DtmScene *s)
{
    free(s->cmds);
    memset(s, 0, sizeof *s);
}

static DtmDrawCmd *scene_next(DtmScene *s)
{
    if (s->len == s->cap) {
        int cap = s->cap ? s->cap * 2 : 512;
        DtmDrawCmd *cmds = realloc(s->cmds, (size_t)cap * sizeof *cmds);
        if (!cmds)
            return NULL;
        s->cmds = cmds;
        s->cap = cap;
    }
    DtmDrawCmd *c = &s->cmds[s->len++];
    memset(c, 0, sizeof *c);
    return c;
}

void dtm_scene_reset(DtmScene *s, int width, int height, DtmColor clear)
{
    s->len = 0;
    s->width = width;
    s->height = height;
    s->clear = clear;
    s->transparent = clear.a < 255;
}

void dtm_scene_rect(DtmScene *s, DtmRect r, DtmColor color)
{
    if (r.w <= 0.0f || r.h <= 0.0f || color.a == 0)
        return;
    DtmDrawCmd *c = scene_next(s);
    if (!c)
        return;
    c->type = DTM_DRAW_RECT;
    c->rect = r;
    c->color = color;
}

void dtm_scene_glyph(DtmScene *s, DtmRect r, uint32_t cp, DtmColor color,
                    bool bold, bool italic, float glow, const DtmFont *font)
{
    if (cp == 0 || cp == ' ' || color.a == 0)
        return;
    DtmDrawCmd *c = scene_next(s);
    if (!c)
        return;
    c->type = DTM_DRAW_GLYPH;
    c->rect = r;
    c->color = color;
    c->cp = cp;
    c->bold = bold ? 1 : 0;
    c->italic = italic ? 1 : 0;
    c->glow = dtm_clampf(glow, 0.0f, 1.0f);
    c->font = font;
}

void dtm_scene_clip(DtmScene *s, DtmRect r)
{
    DtmDrawCmd *c = scene_next(s);
    if (!c)
        return;
    c->type = DTM_DRAW_CLIP;
    c->rect = r;
}

static atomic_uint_fast64_t g_tag_space;

uint64_t dtm_scene_tag_base(void)
{
    return (atomic_fetch_add(&g_tag_space, 1) + 1) << 24;
}

void dtm_scene_image(DtmScene *s, DtmRect r, const uint8_t *rgba, int w, int h,
                    uint64_t tag)
{
    if (!rgba || w <= 0 || h <= 0 || r.w <= 0.0f || r.h <= 0.0f)
        return;
    DtmDrawCmd *c = scene_next(s);
    if (!c)
        return;
    c->type = DTM_DRAW_IMAGE;
    c->rect = r;
    c->rgba = rgba;
    c->img_w = w;
    c->img_h = h;
    c->image_tag = tag;
}
