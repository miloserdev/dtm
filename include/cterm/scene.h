#ifndef CTERM_SCENE_H
#define CTERM_SCENE_H

#include "cterm/common.h"
#include "cterm/font.h"

typedef enum {
    CT_DRAW_RECT = 0,
    CT_DRAW_GLYPH,
    CT_DRAW_CLIP,
    CT_DRAW_IMAGE,
} CtDrawType;

typedef struct {
    CtDrawType type;
    CtRect rect;
    CtColor color;
    uint32_t cp;
    uint8_t bold;
    uint8_t italic;
    float glow;      /* 0..1, renderer picks radius */
    const uint8_t *rgba; /* CT_DRAW_IMAGE: RGBA8888 pixels */
    int img_w, img_h;
    uint64_t image_tag;
    const CtFont *font; /* glyph font, NULL = backend default */
} CtDrawCmd;

typedef struct {
    CtDrawCmd *cmds;
    int len;
    int cap;
    CtColor clear;
    int width, height;
    bool transparent;
} CtScene;

void ct_scene_init(CtScene *s);
void ct_scene_free(CtScene *s);
void ct_scene_reset(CtScene *s, int width, int height, CtColor clear);
void ct_scene_rect(CtScene *s, CtRect r, CtColor color);
void ct_scene_glyph(CtScene *s, CtRect r, uint32_t cp, CtColor color,
                    bool bold, bool italic, float glow, const CtFont *font);
void ct_scene_clip(CtScene *s, CtRect r);
void ct_scene_image(CtScene *s, CtRect r, const uint8_t *rgba, int w, int h,
                    uint64_t tag);

#endif
