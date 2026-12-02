#ifndef DTM_FONT_H
#define DTM_FONT_H

#include "dtm/common.h"

typedef struct DtmFont DtmFont;

typedef struct {
    int cell_w, cell_h;
    int ascent, descent;
    int baseline;
    int px_size;
} DtmFontMetrics;

typedef struct {
    const uint8_t *bitmap; /* w*h grayscale, owned by the font */
    int w, h;
    int bearing_x, bearing_y;
    int advance;
} DtmGlyph;

DtmFont *dtm_font_create(const char *family, int pt_size, float line_height,
                       char *err, size_t errsz);
DtmFont *dtm_font_create_ex(const char *family, int pt_size, int weight,
                          float line_height, char *err, size_t errsz);
void dtm_font_destroy(DtmFont *font);
void dtm_font_global_fini(void);
const DtmFontMetrics *dtm_font_metrics(const DtmFont *font);
const DtmGlyph *dtm_font_glyph(DtmFont *font, uint32_t cp, bool bold, bool italic);
int dtm_font_advance(DtmFont *font, uint32_t cp, bool bold, bool italic);

#endif
