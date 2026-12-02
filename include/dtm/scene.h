#ifndef DTM_SCENE_H
#define DTM_SCENE_H

#include "dtm/common.h"
#include "dtm/font.h"

typedef enum {
    DTM_DRAW_RECT = 0,
    DTM_DRAW_GLYPH,
    DTM_DRAW_CLIP,
    DTM_DRAW_IMAGE,
} DtmDrawType;

typedef struct {
    DtmDrawType type;
    DtmRect rect;
    DtmColor color;
    uint32_t cp;
    uint8_t bold;
    uint8_t italic;
    float glow;      /* 0..1, renderer picks radius */
    const uint8_t *rgba; /* DTM_DRAW_IMAGE: RGBA8888 pixels */
    int img_w, img_h;
    uint64_t image_tag;
    const DtmFont *font; /* glyph font, NULL = backend default */
} DtmDrawCmd;

typedef struct {
    DtmDrawCmd *cmds;
    int len;
    int cap;
    DtmColor clear;
    int width, height;
    bool transparent;
} DtmScene;

void dtm_scene_init(DtmScene *s);
void dtm_scene_free(DtmScene *s);
void dtm_scene_reset(DtmScene *s, int width, int height, DtmColor clear);
void dtm_scene_rect(DtmScene *s, DtmRect r, DtmColor color);
void dtm_scene_glyph(DtmScene *s, DtmRect r, uint32_t cp, DtmColor color,
                    bool bold, bool italic, float glow, const DtmFont *font);
void dtm_scene_clip(DtmScene *s, DtmRect r);
void dtm_scene_image(DtmScene *s, DtmRect r, const uint8_t *rgba, int w, int h,
                    uint64_t tag);
/* Unique namespace for image texture tags: views take a base once so their
 * per-frame tags never collide with another view's cached textures. */
uint64_t dtm_scene_tag_base(void);

#endif
