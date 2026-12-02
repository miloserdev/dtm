#ifndef DTM_BACKEND_SOFT_RENDER_H
#define DTM_BACKEND_SOFT_RENDER_H

#include "dtm/backend.h"

typedef struct {
    uint32_t *canvas;
    int w, h;
    bool have_mouse;
    int mx, my;
} DtmSoftRenderer;

/* Rasterize a scene into an XRGB8888 canvas, one pixel per uint32. */
void dtm_soft_render(DtmSoftRenderer *r, DtmFont *font, const DtmScene *scene);

#endif
