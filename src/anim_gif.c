#include "dtm/anim_gif.h"

#include <stdlib.h>
#include <string.h>

#ifdef DTM_HAVE_GIF

#include <gif_lib.h>

#define GIF_MAX_SIDE 4096
#define GIF_MAX_BYTES (256u << 20)

typedef struct {
    unsigned char r, g, b;
} Rgb;

struct DtmGifAnim {
    int w, h, nframes;
    uint8_t **frames; /* RGBA8888 */
    uint16_t *delays; /* ms */
};

DtmGifAnim *dtm_gif_load(const char *path, char *err, size_t errsz)
{
    int gerr = 0;
    GifFileType *gif = DGifOpenFileName(path, &gerr);
    if (!gif) {
        snprintf(err, errsz, "cannot open gif: %s",
                 GifErrorString(gerr) ? GifErrorString(gerr) : "error");
        return NULL;
    }
    if (DGifSlurp(gif) != GIF_OK) {
        snprintf(err, errsz, "cannot decode gif");
        DGifCloseFile(gif, NULL);
        return NULL;
    }
    const int gw = gif->SWidth, gh = gif->SHeight;
    if (gw <= 0 || gh <= 0 || gw > GIF_MAX_SIDE || gh > GIF_MAX_SIDE ||
        gif->ImageCount <= 0) {
        snprintf(err, errsz, "unsupported gif size");
        DGifCloseFile(gif, NULL);
        return NULL;
    }
    const size_t one = (size_t)gw * (size_t)gh * 4;
    if (one * (size_t)gif->ImageCount > GIF_MAX_BYTES) {
        snprintf(err, errsz, "gif too large");
        DGifCloseFile(gif, NULL);
        return NULL;
    }

    DtmGifAnim *g = calloc(1, sizeof *g);
    Rgb *canvas = calloc((size_t)gw * (size_t)gh, sizeof *canvas);
    int *pdisp = calloc((size_t)gif->ImageCount, sizeof *pdisp);
    int *pl = calloc((size_t)gif->ImageCount, sizeof *pl);
    int *pt = calloc((size_t)gif->ImageCount, sizeof *pt);
    int *pw = calloc((size_t)gif->ImageCount, sizeof *pw);
    int *ph = calloc((size_t)gif->ImageCount, sizeof *ph);
    uint8_t **frames = calloc((size_t)gif->ImageCount, sizeof *frames);
    uint16_t *delays = calloc((size_t)gif->ImageCount, sizeof *delays);
    int n = 0;
    if (!g || !canvas || !pdisp || !pl || !pt || !pw || !ph || !frames ||
        !delays) {
        snprintf(err, errsz, "out of memory");
        goto fail;
    }

    for (int i = 0; i < gif->ImageCount; i++) {
        SavedImage *img = &gif->SavedImages[i];
        GraphicsControlBlock gcb;
        memset(&gcb, 0, sizeof gcb);
        gcb.DisposalMode = DISPOSAL_UNSPECIFIED;
        gcb.TransparentColor = NO_TRANSPARENT_COLOR;
        DGifSavedExtensionToGCB(gif, i, &gcb);

        if (i > 0 && pdisp[i - 1] == DISPOSE_BACKGROUND) {
            for (int y = 0; y < ph[i - 1]; y++)
                for (int x = 0; x < pw[i - 1]; x++) {
                    int px = pl[i - 1] + x, py = pt[i - 1] + y;
                    if (px >= 0 && py >= 0 && px < gw && py < gh)
                        canvas[(size_t)py * gw + px] = (Rgb){0, 0, 0};
                }
        }
        pdisp[i] = gcb.DisposalMode;
        pl[i] = img->ImageDesc.Left;
        pt[i] = img->ImageDesc.Top;
        pw[i] = img->ImageDesc.Width;
        ph[i] = img->ImageDesc.Height;

        ColorMapObject *cmap =
            img->ImageDesc.ColorMap ? img->ImageDesc.ColorMap : gif->SColorMap;
        if (cmap) {
            int l = img->ImageDesc.Left, t = img->ImageDesc.Top;
            for (int y = 0; y < img->ImageDesc.Height; y++)
                for (int x = 0; x < img->ImageDesc.Width; x++) {
                    int idx =
                        img->RasterBits[(size_t)y * img->ImageDesc.Width + x];
                    if (idx == gcb.TransparentColor)
                        continue;
                    if (idx >= cmap->ColorCount)
                        continue;
                    int px = l + x, py = t + y;
                    if (px < 0 || py < 0 || px >= gw || py >= gh)
                        continue;
                    GifColorType c = cmap->Colors[idx];
                    canvas[(size_t)py * gw + px] = (Rgb){c.Red, c.Green, c.Blue};
                }
        }

        uint8_t *rgba = malloc(one);
        if (!rgba)
            break;
        for (size_t p = 0; p < (size_t)gw * (size_t)gh; p++) {
            rgba[p * 4 + 0] = canvas[p].r;
            rgba[p * 4 + 1] = canvas[p].g;
            rgba[p * 4 + 2] = canvas[p].b;
            rgba[p * 4 + 3] = 255;
        }
        frames[n] = rgba;
        int d = gcb.DelayTime * 10;
        if (d <= 0)
            d = 100;
        if (d < 20)
            d = 20;
        if (d > 10000)
            d = 10000;
        delays[n] = (uint16_t)d;
        n++;
    }

    g->w = gw;
    g->h = gh;
    g->nframes = n;
    g->frames = frames;
    g->delays = delays;
    frames = NULL;
    delays = NULL;

fail:
    if (frames) {
        for (int i = 0; i < gif->ImageCount; i++)
            free(frames[i]);
        free(frames);
    }
    free(delays);
    free(canvas);
    free(pdisp);
    free(pl);
    free(pt);
    free(pw);
    free(ph);
    DGifCloseFile(gif, NULL);
    if (!g || g->nframes <= 0) {
        dtm_gif_free(g);
        if (err[0] == '\0')
            snprintf(err, errsz, "no frames decoded");
        return NULL;
    }
    return g;
}

void dtm_gif_free(DtmGifAnim *g)
{
    if (!g)
        return;
    if (g->frames) {
        for (int i = 0; i < g->nframes; i++)
            free(g->frames[i]);
        free(g->frames);
    }
    free(g->delays);
    free(g);
}

int dtm_gif_width(const DtmGifAnim *g) { return g ? g->w : 0; }
int dtm_gif_height(const DtmGifAnim *g) { return g ? g->h : 0; }
int dtm_gif_frames(const DtmGifAnim *g) { return g ? g->nframes : 0; }

const uint8_t *dtm_gif_frame(const DtmGifAnim *g, int idx)
{
    if (!g || idx < 0 || idx >= g->nframes)
        return NULL;
    return g->frames[idx];
}

int dtm_gif_delay_ms(const DtmGifAnim *g, int idx)
{
    if (!g || idx < 0 || idx >= g->nframes)
        return 100;
    return g->delays[idx];
}

#else /* !DTM_HAVE_GIF */

DtmGifAnim *dtm_gif_load(const char *path, char *err, size_t errsz)
{
    (void)path;
    snprintf(err, errsz, "gif support not compiled in (giflib missing)");
    return NULL;
}

void dtm_gif_free(DtmGifAnim *g) { (void)g; }
int dtm_gif_width(const DtmGifAnim *g) { (void)g; return 0; }
int dtm_gif_height(const DtmGifAnim *g) { (void)g; return 0; }
int dtm_gif_frames(const DtmGifAnim *g) { (void)g; return 0; }
const uint8_t *dtm_gif_frame(const DtmGifAnim *g, int idx)
{
    (void)g;
    (void)idx;
    return NULL;
}
int dtm_gif_delay_ms(const DtmGifAnim *g, int idx)
{
    (void)g;
    (void)idx;
    return 100;
}

#endif /* DTM_HAVE_GIF */
