#include "cterm/scene.h"

void ct_scene_init(CtScene *s)
{
    memset(s, 0, sizeof *s);
}

void ct_scene_free(CtScene *s)
{
    free(s->cmds);
    memset(s, 0, sizeof *s);
}

static CtDrawCmd *scene_next(CtScene *s)
{
    if (s->len == s->cap) {
        int cap = s->cap ? s->cap * 2 : 512;
        CtDrawCmd *cmds = realloc(s->cmds, (size_t)cap * sizeof *cmds);
        if (!cmds)
            return NULL;
        s->cmds = cmds;
        s->cap = cap;
    }
    CtDrawCmd *c = &s->cmds[s->len++];
    memset(c, 0, sizeof *c);
    return c;
}

void ct_scene_reset(CtScene *s, int width, int height, CtColor clear)
{
    s->len = 0;
    s->width = width;
    s->height = height;
    s->clear = clear;
    s->transparent = clear.a < 255;
}

void ct_scene_rect(CtScene *s, CtRect r, CtColor color)
{
    if (r.w <= 0.0f || r.h <= 0.0f || color.a == 0)
        return;
    CtDrawCmd *c = scene_next(s);
    if (!c)
        return;
    c->type = CT_DRAW_RECT;
    c->rect = r;
    c->color = color;
}

void ct_scene_glyph(CtScene *s, CtRect r, uint32_t cp, CtColor color,
                    bool bold, bool italic, float glow, const CtFont *font)
{
    if (cp == 0 || cp == ' ' || color.a == 0)
        return;
    CtDrawCmd *c = scene_next(s);
    if (!c)
        return;
    c->type = CT_DRAW_GLYPH;
    c->rect = r;
    c->color = color;
    c->cp = cp;
    c->bold = bold ? 1 : 0;
    c->italic = italic ? 1 : 0;
    c->glow = ct_clampf(glow, 0.0f, 1.0f);
    c->font = font;
}

void ct_scene_clip(CtScene *s, CtRect r)
{
    CtDrawCmd *c = scene_next(s);
    if (!c)
        return;
    c->type = CT_DRAW_CLIP;
    c->rect = r;
}

void ct_scene_image(CtScene *s, CtRect r, const uint8_t *rgba, int w, int h,
                    uint64_t tag)
{
    if (!rgba || w <= 0 || h <= 0 || r.w <= 0.0f || r.h <= 0.0f)
        return;
    CtDrawCmd *c = scene_next(s);
    if (!c)
        return;
    c->type = CT_DRAW_IMAGE;
    c->rect = r;
    c->rgba = rgba;
    c->img_w = w;
    c->img_h = h;
    c->image_tag = tag;
}
