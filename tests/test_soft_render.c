#include "dtm/scene.h"
#include "soft_render.h"

static int failures;

#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                    \
        }                                                                  \
    } while (0)

static uint32_t px(DtmSoftRenderer *r, int x, int y)
{
    return r->canvas[(size_t)y * (size_t)r->w + (size_t)x];
}

int main(void)
{
    const int W = 64, H = 32;
    DtmScene sc;
    dtm_scene_init(&sc);
    dtm_scene_reset(&sc, W, H, (DtmColor){0x10, 0x20, 0x30, 0xff});

    /* opaque rect over the clear color */
    dtm_scene_rect(&sc, (DtmRect){4.0f, 4.0f, 20.0f, 10.0f},
                  (DtmColor){0xff, 0x00, 0x00, 0xff});

    /* clipped rect: only the part inside the clip must be drawn */
    dtm_scene_clip(&sc, (DtmRect){0.0f, 0.0f, 16.0f, (float)H});
    dtm_scene_rect(&sc, (DtmRect){0.0f, 0.0f, 32.0f, 8.0f},
                  (DtmColor){0x00, 0xff, 0x00, 0xff});
    dtm_scene_clip(&sc, (DtmRect){0.0f, 0.0f, (float)W, (float)H});

    /* alpha-blended rect over the clear color */
    dtm_scene_rect(&sc, (DtmRect){40.0f, 20.0f, 8.0f, 4.0f},
                  (DtmColor){0xff, 0x00, 0x00, 0x80});

    /* image draw */
    static const uint8_t img[4] = {0x00, 0x00, 0xff, 0xff};
    dtm_scene_image(&sc, (DtmRect){50.0f, 4.0f, 4.0f, 4.0f}, img, 1, 1, 1);

    DtmSoftRenderer r;
    memset(&r, 0, sizeof r);
    r.canvas = malloc((size_t)W * (size_t)H * sizeof *r.canvas);
    r.w = W;
    r.h = H;
    CHECK(r.canvas != NULL);

    dtm_soft_render(&r, NULL, &sc);

    /* green rect (drawn after red) covers rows 0..7 inside the clip */
    CHECK(px(&r, 0, 0) == 0x00ff00);
    CHECK(px(&r, 5, 5) == 0x00ff00);
    CHECK(px(&r, 12, 2) == 0x00ff00);
    CHECK(px(&r, 20, 2) == 0x102030); /* outside the clip */
    /* red rect visible below the green one */
    CHECK(px(&r, 5, 9) == 0xff0000);
    /* 50% red over bg: (255*128+16*127+127)/255 = 0x88, g=0x10, b=0x18 */
    CHECK(px(&r, 41, 21) == 0x881018);
    CHECK(px(&r, 51, 5) == 0x0000ff);
    CHECK(px(&r, 63, 31) == 0x102030);

    free(r.canvas);
    dtm_scene_free(&sc);

    if (failures) {
        fprintf(stderr, "%d test(s) failed\n", failures);
        return 1;
    }
    printf("all soft render tests passed\n");
    return 0;
}
