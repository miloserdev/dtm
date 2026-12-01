#ifndef CTERM_BACKEND_SOFT_RENDER_H
#define CTERM_BACKEND_SOFT_RENDER_H

#include "cterm/backend.h"

typedef struct {
    uint32_t *canvas;
    int w, h;
    bool have_mouse;
    int mx, my;
} CtSoftRenderer;

/* Rasterize a scene into an XRGB8888 canvas, one pixel per uint32. */
void ct_soft_render(CtSoftRenderer *r, CtFont *font, const CtScene *scene);

#endif
