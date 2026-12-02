#include "dtm/font.h"
#include <locale.h>

static int failures;
#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                    \
        }                                                                  \
    } while (0)

static bool glyph_has_pixels(const DtmGlyph *g)
{
    if (!g || g->w <= 0 || g->h <= 0 || !g->bitmap)
        return false;
    for (int i = 0; i < g->w * g->h; i++)
        if (g->bitmap[i])
            return true;
    return false;
}

int main(void)
{
    setlocale(LC_ALL, "");
    char err[256] = {0};
    DtmFont *font = dtm_font_create("DejaVu Sans Mono", 14, 1.25f, err,
                                  sizeof err);
    CHECK(font != NULL);
    if (!font)
        return 1;

    const DtmFontMetrics *m = dtm_font_metrics(font);
    CHECK(m->cell_w > 0 && m->cell_h > 0);

    const DtmGlyph *a = dtm_font_glyph(font, 'A', false, false);
    CHECK(glyph_has_pixels(a));

    const DtmGlyph *p = dtm_font_glyph(font, 0x43F, false, false);
    CHECK(glyph_has_pixels(p));

    const DtmGlyph *w = dtm_font_glyph(font, 0x4F60, false, false);
    CHECK(w != NULL);

    const DtmGlyph *icon = dtm_font_glyph(font, 0xE0B0, false, false);
    CHECK(icon != NULL);

    uint32_t cp = 0;
    CHECK(dtm_utf8_decode("\u043F", 2, &cp) == 2 && cp == 0x43F);
    CHECK(dtm_utf8_decode("\u4F60", 3, &cp) == 3 && cp == 0x4F60);
    CHECK(dtm_utf8_decode("\U0001F600", 4, &cp) == 4 && cp == 0x1F600);
    CHECK(dtm_utf8_decode("\x80", 1, &cp) == 1 && cp == 0xFFFD);
    CHECK(dtm_utf8_decode("\xD0", 1, &cp) == 1 && cp == 0xFFFD);

    dtm_font_destroy(font);
    dtm_font_global_fini();
    if (failures) {
        fprintf(stderr, "%d test(s) failed\n", failures);
        return 1;
    }
    printf("all font tests passed\n");
    return 0;
}
