#ifndef CTERM_FONT_H
#define CTERM_FONT_H

#include "cterm/common.h"

typedef struct CtFont CtFont;

typedef struct {
    int cell_w, cell_h;
    int ascent, descent;
    int baseline;
    int px_size;
} CtFontMetrics;

typedef struct {
    const uint8_t *bitmap; /* w*h grayscale, owned by the font */
    int w, h;
    int bearing_x, bearing_y;
    int advance;
} CtGlyph;

CtFont *ct_font_create(const char *family, int pt_size, float line_height,
                       char *err, size_t errsz);
CtFont *ct_font_create_ex(const char *family, int pt_size, int weight,
                          float line_height, char *err, size_t errsz);
void ct_font_destroy(CtFont *font);
void ct_font_global_fini(void);
const CtFontMetrics *ct_font_metrics(const CtFont *font);
const CtGlyph *ct_font_glyph(CtFont *font, uint32_t cp, bool bold, bool italic);
int ct_font_advance(CtFont *font, uint32_t cp, bool bold, bool italic);

#endif
