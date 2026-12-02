#include "dtm/font.h"

#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_SYNTHESIS_H

#define GLYPH_CACHE_SIZE 8192

typedef struct {
    uint32_t key;
    DtmGlyph glyph;
    bool used;
} GlyphSlot;

struct DtmFont {
    FT_Library lib;
    FT_Face face;
    FT_Face fallback;
    DtmFontMetrics metrics;
    GlyphSlot *cache;
    int cache_cap;
    int weight;       /* requested CSS weight 100..900 */
    int face_weight;  /* fontconfig weight of the matched face */
};

static bool fc_init_done;

static int fc_weight_from_css(int weight)
{
    if (weight <= 100) return FC_WEIGHT_THIN;
    if (weight <= 200) return FC_WEIGHT_EXTRALIGHT;
    if (weight <= 300) return FC_WEIGHT_LIGHT;
    if (weight <= 400) return FC_WEIGHT_REGULAR;
    if (weight <= 500) return FC_WEIGHT_MEDIUM;
    if (weight <= 600) return FC_WEIGHT_DEMIBOLD;
    if (weight <= 700) return FC_WEIGHT_BOLD;
    if (weight <= 800) return FC_WEIGHT_EXTRABOLD;
    return FC_WEIGHT_BLACK;
}

static FT_Face match_face(FT_Library lib, const char *family, int px,
                          int weight, int *face_weight)
{
    if (!fc_init_done) {
        FcInit();
        fc_init_done = true;
    }
    FcPattern *pat = FcNameParse((const FcChar8 *)(family && *family ? family : "monospace"));
    if (!pat)
        return NULL;
    FcPatternAddInteger(pat, FC_WEIGHT, fc_weight_from_css(weight));
    FcConfigSubstitute(NULL, pat, FcMatchPattern);
    FcDefaultSubstitute(pat);
    FcResult res;
    FcPattern *match = FcFontMatch(NULL, pat, &res);
    FcPatternDestroy(pat);
    if (!match)
        return NULL;

    FcChar8 *file = NULL;
    FT_Face face = NULL;
    int fw = FC_WEIGHT_REGULAR;
    FcPatternGetInteger(match, FC_WEIGHT, 0, &fw);
    if (face_weight)
        *face_weight = fw;
    if (FcPatternGetString(match, FC_FILE, 0, &file) == FcResultMatch)
        FT_New_Face(lib, (const char *)file, 0, &face);
    FcPatternDestroy(match);
    if (face)
        FT_Set_Pixel_Sizes(face, 0, (FT_UInt)px);
    return face;
}

static uint32_t glyph_key(uint32_t cp, bool bold, bool italic)
{
    return cp | (bold ? 0x2000000u : 0u) | (italic ? 0x4000000u : 0u);
}

static void glyph_fill_empty(DtmGlyph *g)
{
    memset(g, 0, sizeof *g);
}

static bool glyph_load(DtmFont *font, uint32_t cp, bool bold, bool italic,
                       DtmGlyph *out)
{
    FT_Face face = font->face;
    FT_UInt idx = FT_Get_Char_Index(face, cp);
    if (idx == 0 && font->fallback &&
        FT_Get_Char_Index(font->fallback, cp) != 0)
        face = font->fallback;

    if (FT_Load_Char(face, cp, FT_LOAD_DEFAULT) != 0) {
        if (face != font->face && FT_Load_Char(font->face, cp, FT_LOAD_DEFAULT) == 0) {
            face = font->face;
        } else {
            glyph_fill_empty(out);
            return true;
        }
    }

    FT_GlyphSlot slot = face->glyph;
    bool synth_bold = bold;
    if (!synth_bold && face == font->face && font->weight >= 600 &&
        font->face_weight < FC_WEIGHT_DEMIBOLD)
        synth_bold = true;
    if (synth_bold)
        FT_GlyphSlot_Embolden(slot);
    if (italic)
        FT_GlyphSlot_Oblique(slot);
    FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL);

    glyph_fill_empty(out);
    out->bearing_x = slot->bitmap_left;
    out->bearing_y = slot->bitmap_top;
    out->advance = (int)(slot->advance.x >> 6);

    int w = (int)slot->bitmap.width;
    int h = (int)slot->bitmap.rows;
    if (w <= 0 || h <= 0)
        return true;

    uint8_t *buf = malloc((size_t)w * (size_t)h);
    if (!buf)
        return false;
    if (slot->bitmap.pixel_mode == FT_PIXEL_MODE_MONO) {
        for (int y = 0; y < h; y++) {
            const uint8_t *row = slot->bitmap.buffer + (size_t)y * slot->bitmap.pitch;
            for (int x = 0; x < w; x++)
                buf[y * w + x] = (row[x >> 3] & (0x80 >> (x & 7))) ? 255 : 0;
        }
    } else {
        for (int y = 0; y < h; y++)
            memcpy(buf + (size_t)y * w,
                   slot->bitmap.buffer + (size_t)y * slot->bitmap.pitch,
                   (size_t)w);
    }
    out->bitmap = buf;
    out->w = w;
    out->h = h;
    return true;
}

static void glyph_cache_put(DtmFont *font, uint32_t key, DtmGlyph *g)
{
    uint32_t idx = (key * 2654435761u) % (uint32_t)font->cache_cap;
    GlyphSlot *slot = &font->cache[idx];
    if (slot->used)
        free((void *)slot->glyph.bitmap);
    slot->used = true;
    slot->key = key;
    slot->glyph = *g;
}

DtmFont *dtm_font_create(const char *family, int pt_size, float line_height,
                       char *err, size_t errsz)
{
    return dtm_font_create_ex(family, pt_size, 400, line_height, err, errsz);
}

DtmFont *dtm_font_create_ex(const char *family, int pt_size, int weight,
                          float line_height, char *err, size_t errsz)
{
    DtmFont *font = calloc(1, sizeof *font);
    if (!font)
        return NULL;
    if (FT_Init_FreeType(&font->lib) != 0) {
        snprintf(err, errsz, "cannot initialize FreeType");
        free(font);
        return NULL;
    }

    int px = (int)lroundf((float)pt_size * 96.0f / 72.0f);
    if (px < 4) px = 4;
    font->weight = weight;
    font->face_weight = FC_WEIGHT_REGULAR;
    font->face = match_face(font->lib, family, px, weight, &font->face_weight);
    if (!font->face) {
        font->face = match_face(font->lib, "monospace", px, weight,
                                &font->face_weight);
        if (!font->face) {
            snprintf(err, errsz, "cannot load font '%s'", family);
            FT_Done_FreeType(font->lib);
            free(font);
            return NULL;
        }
    }
    int fallback_weight = FC_WEIGHT_REGULAR;
    font->fallback = match_face(font->lib,
                                "Hack Nerd Font Mono,Noto Sans Mono,monospace",
                                px, 400, &fallback_weight);
    if (font->fallback && font->fallback == font->face) {
        FT_Done_Face(font->fallback);
        font->fallback = NULL;
    }

    font->cache_cap = GLYPH_CACHE_SIZE;
    font->cache = calloc((size_t)font->cache_cap, sizeof *font->cache);
    if (!font->cache) {
        snprintf(err, errsz, "out of memory");
        dtm_font_destroy(font);
        return NULL;
    }

    FT_Size_Metrics *sm = &font->face->size->metrics;
    int asc = (int)(sm->ascender >> 6);
    int desc = (int)(-sm->descender >> 6);
    if (asc <= 0) asc = px;
    if (desc <= 0) desc = px / 4;
    int line_h = (int)lroundf((float)px * line_height);
    if (line_h < asc + desc)
        line_h = asc + desc;
    if (line_h < 1) line_h = 1;

    int cell_w = px / 2;
    if (FT_Load_Char(font->face, 'M', FT_LOAD_DEFAULT) == 0) {
        int hinted = (int)(font->face->glyph->advance.x >> 6);
        FT_Pos linear = font->face->glyph->linearHoriAdvance;
        cell_w = linear > 0 ? (int)lroundf((float)linear / 65536.0f)
                            : hinted;
        if (cell_w < 1)
            cell_w = hinted;
    }
    if (cell_w < 1) cell_w = px / 2;
    if (cell_w < 1) cell_w = 1;

    font->metrics.cell_w = cell_w;
    font->metrics.cell_h = line_h;
    font->metrics.ascent = asc;
    font->metrics.descent = desc;
    font->metrics.baseline = asc + (line_h - (asc + desc)) / 2;
    font->metrics.px_size = px;
    return font;
}

void dtm_font_global_fini(void)
{
    if (fc_init_done) {
        FcFini();
        fc_init_done = false;
    }
}

void dtm_font_destroy(DtmFont *font)
{
    if (!font)
        return;
    if (font->cache) {
        for (int i = 0; i < font->cache_cap; i++) {
            if (font->cache[i].used)
                free((void *)font->cache[i].glyph.bitmap);
        }
        free(font->cache);
    }
    if (font->fallback && font->fallback != font->face)
        FT_Done_Face(font->fallback);
    if (font->face)
        FT_Done_Face(font->face);
    if (font->lib)
        FT_Done_FreeType(font->lib);
    free(font);
}

const DtmFontMetrics *dtm_font_metrics(const DtmFont *font)
{
    return &font->metrics;
}

int dtm_font_advance(DtmFont *font, uint32_t cp, bool bold, bool italic)
{
    const DtmGlyph *g = dtm_font_glyph(font, cp, bold, italic);
    return g ? g->advance : 0;
}

const DtmGlyph *dtm_font_glyph(DtmFont *font, uint32_t cp, bool bold, bool italic)
{
    if (!font || cp == 0)
        return NULL;
    uint32_t key = glyph_key(cp, bold, italic);
    uint32_t idx = (key * 2654435761u) % (uint32_t)font->cache_cap;
    GlyphSlot *slot = &font->cache[idx];
    if (slot->used && slot->key == key)
        return &slot->glyph;

    DtmGlyph glyph;
    if (!glyph_load(font, cp, bold, italic, &glyph))
        return NULL;
    glyph_cache_put(font, key, &glyph);
    return &font->cache[idx].glyph;
}
