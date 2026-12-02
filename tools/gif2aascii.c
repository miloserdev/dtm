/*
 * gif2aascii — convert an animated GIF into a .aascii (animated ASCII) file.
 *
 * .aascii v2 format (UTF-8 text):
 *
 *   aascii 2
 *   width <cols>
 *   height <rows>
 *   frames <count>
 *   fps <frames per second>
 *   palette <rrggbb> <rrggbb> ...      (up to 54 entries)
 *   <blank line>
 *   <frames: <height> rows, each row a run of cells>
 *
 * A cell is one color-index character ('0'..'9' = 0..9, 'a'..'v' = 10..31,
 * 'A'..'V' = 32..53) followed by the glyph (one UTF-8 codepoint).
 *
 * v1 (monochrome) files without the palette line are still accepted by the
 * player; -m writes v1 output (plain glyph rows).
 *
 * Usage: gif2aascii [-w cols] [-h rows] [-p palette] [-r ramp] [-m]
 *                   input.gif output.aascii
 * Palettes: ascii (" .:-=+*#%@"), blocks (" ░▒▓█"), squares (" ·□▣■"),
 *           dither (ordered 4x4 Bayer, " █"). -r overrides with a ramp.
 */
#include <gif_lib.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    unsigned char r, g, b;
} Rgb;

typedef enum { PAL_ASCII, PAL_BLOCKS, PAL_SQUARES, PAL_DITHER } Palette;

typedef struct {
    int lum;
    Rgb color;
    uint32_t cp;
} ACell;

static const char *palette_ramp(Palette p)
{
    switch (p) {
    case PAL_BLOCKS: return " ░▒▓█";
    case PAL_SQUARES: return " ·□▣■";
    case PAL_DITHER: return " █";
    default: return " .:-=+*#%@";
    }
}

static void usage(const char *prog)
{
    fprintf(stderr,
            "usage: %s [-w cols] [-h rows] [-p ascii|blocks|squares|dither] "
            "[-r ramp] [-m] input.gif output.aascii\n",
            prog);
}

static int utf8_decode1(const char *s, uint32_t *cp)
{
    const unsigned char *u = (const unsigned char *)s;
    if (u[0] < 0x80) {
        *cp = u[0];
        return 1;
    }
    if ((u[0] & 0xe0) == 0xc0 && (u[1] & 0xc0) == 0x80) {
        *cp = ((uint32_t)(u[0] & 0x1f) << 6) | (u[1] & 0x3f);
        return 2;
    }
    if ((u[0] & 0xf0) == 0xe0 && (u[1] & 0xc0) == 0x80 &&
        (u[2] & 0xc0) == 0x80) {
        *cp = ((uint32_t)(u[0] & 0x0f) << 12) |
              ((uint32_t)(u[1] & 0x3f) << 6) | (u[2] & 0x3f);
        return 3;
    }
    if ((u[0] & 0xf8) == 0xf0 && (u[1] & 0xc0) == 0x80 &&
        (u[2] & 0xc0) == 0x80 && (u[3] & 0xc0) == 0x80) {
        *cp = ((uint32_t)(u[0] & 0x07) << 18) |
              ((uint32_t)(u[1] & 0x3f) << 12) |
              ((uint32_t)(u[2] & 0x3f) << 6) | (u[3] & 0x3f);
        return 4;
    }
    *cp = '?';
    return 1;
}

static int utf8_encode(uint32_t cp, char *out)
{
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (char)(0xc0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3f));
        return 2;
    }
    out[0] = (char)(0xe0 | (cp >> 12));
    out[1] = (char)(0x80 | ((cp >> 6) & 0x3f));
    out[2] = (char)(0x80 | (cp & 0x3f));
    return 3;
}

static const int bayer4[4][4] = {
    {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

static char color_char(int idx)
{
    if (idx < 10)
        return (char)('0' + idx);
    if (idx < 36)
        return (char)('a' + idx - 10);
    return (char)('A' + idx - 36);
}

#define MAX_PAL 54

/* composite GIF frames (offsets, transparency, disposal), then downsample */
static bool render_gif(const char *path, int cols, int rows,
                       ACell ***frames_out, int *nframes_out, float *fps_out,
                       int *used_cols, int *used_rows)
{
    int err = 0;
    GifFileType *gif = DGifOpenFileName(path, &err);
    if (!gif) {
        fprintf(stderr, "gif2aascii: cannot open %s: %s\n", path,
                GifErrorString(err) ? GifErrorString(err) : "error");
        return false;
    }
    if (DGifSlurp(gif) != GIF_OK) {
        fprintf(stderr, "gif2aascii: cannot decode %s\n", path);
        DGifCloseFile(gif, NULL);
        return false;
    }
    const int gw = gif->SWidth, gh = gif->SHeight;
    if (gw <= 0 || gh <= 0 || gif->ImageCount <= 0) {
        fprintf(stderr, "gif2aascii: empty gif\n");
        DGifCloseFile(gif, NULL);
        return false;
    }
    if (cols <= 0)
        cols = 100;
    if (rows <= 0) {
        /* terminal cells are ~ (cell_w/cell_h) as wide as tall */
        rows = (int)lround((double)cols * (double)gh / (double)gw * 0.42);
        if (rows < 1)
            rows = 1;
    }

    Rgb *canvas = calloc((size_t)gw * (size_t)gh, sizeof *canvas);
    int *prev_disposal = calloc((size_t)gif->ImageCount, sizeof *prev_disposal);
    int *prev_left = calloc((size_t)gif->ImageCount, sizeof *prev_left);
    int *prev_top = calloc((size_t)gif->ImageCount, sizeof *prev_top);
    int *prev_w = calloc((size_t)gif->ImageCount, sizeof *prev_w);
    int *prev_h = calloc((size_t)gif->ImageCount, sizeof *prev_h);
    ACell **frames = calloc((size_t)gif->ImageCount, sizeof *frames);
    if (!canvas || !prev_disposal || !frames) {
        DGifCloseFile(gif, NULL);
        return false;
    }
    const size_t cells_per_frame = (size_t)cols * (size_t)rows;
    int total_frames = 0;
    long delay_sum = 0;
    int delay_n = 0;

    for (int i = 0; i < gif->ImageCount; i++) {
        SavedImage *img = &gif->SavedImages[i];
        GraphicsControlBlock gcb;
        memset(&gcb, 0, sizeof gcb);
        gcb.DisposalMode = DISPOSAL_UNSPECIFIED;
        gcb.TransparentColor = NO_TRANSPARENT_COLOR;
        if (DGifSavedExtensionToGCB(gif, i, &gcb) != GIF_ERROR) {
            if (gcb.DelayTime > 0) {
                delay_sum += gcb.DelayTime;
                delay_n++;
            }
        }

        /* undo the previous frame's disposal before drawing this one */
        if (i > 0 && prev_disposal[i - 1] == DISPOSE_BACKGROUND) {
            int l = prev_left[i - 1], t = prev_top[i - 1];
            int w = prev_w[i - 1], h = prev_h[i - 1];
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++) {
                    int px = l + x, py = t + y;
                    if (px >= 0 && py >= 0 && px < gw && py < gh)
                        canvas[(size_t)py * gw + px] = (Rgb){0, 0, 0};
                }
        }
        prev_disposal[i] = gcb.DisposalMode;
        prev_left[i] = img->ImageDesc.Left;
        prev_top[i] = img->ImageDesc.Top;
        prev_w[i] = img->ImageDesc.Width;
        prev_h[i] = img->ImageDesc.Height;

        ColorMapObject *cmap =
            img->ImageDesc.ColorMap ? img->ImageDesc.ColorMap : gif->SColorMap;
        if (!cmap)
            continue;
        int l = img->ImageDesc.Left, t = img->ImageDesc.Top;
        for (int y = 0; y < img->ImageDesc.Height; y++) {
            for (int x = 0; x < img->ImageDesc.Width; x++) {
                int idx = img->RasterBits[(size_t)y * img->ImageDesc.Width + x];
                if (idx == gcb.TransparentColor)
                    continue;
                int px = l + x, py = t + y;
                if (px < 0 || py < 0 || px >= gw || py >= gh)
                    continue;
                if (idx >= cmap->ColorCount)
                    continue;
                GifColorType c = cmap->Colors[idx];
                canvas[(size_t)py * gw + px] = (Rgb){c.Red, c.Green, c.Blue};
            }
        }

        ACell *cells = calloc(cells_per_frame, sizeof *cells);
        if (!cells)
            break;
        for (int ry = 0; ry < rows; ry++) {
            for (int cx = 0; cx < cols; cx++) {
                /* average the source box for smoother color and density */
                int sx0 = cx * gw / cols, sx1 = (cx + 1) * gw / cols;
                int sy0 = ry * gh / rows, sy1 = (ry + 1) * gh / rows;
                if (sx1 <= sx0)
                    sx1 = sx0 + 1;
                if (sy1 <= sy0)
                    sy1 = sy0 + 1;
                unsigned sr = 0, sg = 0, sb = 0, n = 0;
                for (int sy = sy0; sy < sy1; sy++)
                    for (int sx = sx0; sx < sx1; sx++) {
                        Rgb c = canvas[(size_t)sy * gw + sx];
                        sr += c.r;
                        sg += c.g;
                        sb += c.b;
                        n++;
                    }
                Rgb avg = {(unsigned char)(sr / (n ? n : 1)),
                           (unsigned char)(sg / (n ? n : 1)),
                           (unsigned char)(sb / (n ? n : 1))};
                int lum = (avg.r * 299 + avg.g * 587 + avg.b * 114) / 1000;
                ACell *cell = &cells[(size_t)ry * cols + cx];
                cell->lum = lum;
                cell->color = avg;
            }
        }
        frames[total_frames++] = cells;
    }

    float fps = 10.0f;
    if (delay_n > 0 && delay_sum > 0)
        fps = 100.0f * (float)delay_n / (float)delay_sum;
    if (fps < 1.0f)
        fps = 1.0f;
    if (fps > 60.0f)
        fps = 60.0f;

    *frames_out = frames;
    *nframes_out = total_frames;
    *fps_out = fps;
    *used_cols = cols;
    *used_rows = rows;
    free(canvas);
    free(prev_disposal);
    free(prev_left);
    free(prev_top);
    free(prev_w);
    free(prev_h);
    DGifCloseFile(gif, NULL);
    return total_frames > 0;
}

/* 4096-bucket color histogram -> palette of the most frequent buckets */
static int build_palette(ACell **frames, int nframes, int cols, int rows,
                         Rgb pal[MAX_PAL])
{
    enum { BUCKETS = 4096 };
    static unsigned counts[BUCKETS];
    memset(counts, 0, sizeof counts);
    const size_t cells = (size_t)cols * (size_t)rows;
    for (int f = 0; f < nframes; f++)
        for (size_t i = 0; i < cells; i++) {
            Rgb c = frames[f][i].color;
            unsigned b = ((unsigned)(c.r >> 4) << 8) |
                         ((unsigned)(c.g >> 4) << 4) | (unsigned)(c.b >> 4);
            counts[b]++;
        }
    int pal_n = 0;
    for (int k = 0; k < MAX_PAL; k++) {
        unsigned best = 0, best_i = 0;
        for (unsigned i = 0; i < BUCKETS; i++)
            if (counts[i] > best) {
                best = counts[i];
                best_i = i;
            }
        if (best == 0)
            break;
        counts[best_i] = 0;
        unsigned r = ((best_i >> 8) & 0xf) * 17;
        unsigned g = ((best_i >> 4) & 0xf) * 17;
        unsigned b = (best_i & 0xf) * 17;
        pal[pal_n++] = (Rgb){(unsigned char)r, (unsigned char)g,
                             (unsigned char)b};
    }
    if (pal_n == 0)
        pal[pal_n++] = (Rgb){255, 255, 255};
    return pal_n;
}

static int nearest_color(const Rgb pal[], int pal_n, Rgb c)
{
    int best = 0;
    long best_d = -1;
    for (int i = 0; i < pal_n; i++) {
        long dr = (long)c.r - pal[i].r;
        long dg = (long)c.g - pal[i].g;
        long db = (long)c.b - pal[i].b;
        long d = dr * dr + dg * dg + db * db;
        if (best_d < 0 || d < best_d) {
            best_d = d;
            best = i;
        }
    }
    return best;
}

int main(int argc, char **argv)
{
    int cols = 0, rows = 0;
    Palette pal = PAL_ASCII;
    const char *ramp = NULL;
    bool mono = false;
    int opt;
    while ((opt = getopt(argc, argv, "w:h:p:r:m")) != -1) {
        switch (opt) {
        case 'w': cols = atoi(optarg); break;
        case 'h': rows = atoi(optarg); break;
        case 'p':
            if (!strcmp(optarg, "blocks"))
                pal = PAL_BLOCKS;
            else if (!strcmp(optarg, "squares"))
                pal = PAL_SQUARES;
            else if (!strcmp(optarg, "dither"))
                pal = PAL_DITHER;
            else if (!strcmp(optarg, "ascii"))
                pal = PAL_ASCII;
            else {
                fprintf(stderr, "gif2aascii: unknown palette '%s'\n", optarg);
                return 2;
            }
            break;
        case 'r': pal = PAL_ASCII; ramp = optarg; break;
        case 'm': mono = true; break;
        default: usage(argv[0]); return 2;
        }
    }
    if (!ramp)
        ramp = palette_ramp(pal);
    if (optind + 2 != argc) {
        usage(argv[0]);
        return 2;
    }
    const char *in = argv[optind], *out = argv[optind + 1];

    /* ramp codepoints for glyph selection */
    uint32_t ramp_cp[64];
    int ramp_n = 0;
    for (const char *rp = ramp; *rp && ramp_n < 64;) {
        int adv = utf8_decode1(rp, &ramp_cp[ramp_n]);
        ramp_n++;
        rp += adv;
    }
    if (ramp_n < 2) {
        ramp_cp[0] = ' ';
        ramp_cp[1] = '#';
        ramp_n = 2;
    }

    ACell **frames = NULL;
    int nframes = 0;
    float fps = 10.0f;
    int w = 0, h = 0;
    if (!render_gif(in, cols, rows, &frames, &nframes, &fps, &w, &h))
        return 1;

    for (int f = 0; f < nframes; f++)
        for (size_t i = 0; i < (size_t)w * (size_t)h; i++) {
            ACell *cell = &frames[f][i];
            if (pal == PAL_DITHER) {
                int cx = (int)(i % (size_t)w), ry = (int)(i / (size_t)w);
                int th = (bayer4[ry & 3][cx & 3] * 2 + 1) * 255 / 32;
                cell->cp = cell->lum > th ? ramp_cp[ramp_n - 1] : ramp_cp[0];
            } else {
                int ri = cell->lum * (ramp_n - 1) / 255;
                if (ri < 0)
                    ri = 0;
                if (ri >= ramp_n)
                    ri = ramp_n - 1;
                cell->cp = ramp_cp[ri];
            }
        }

    Rgb pal_entries[MAX_PAL];
    int pal_n = 0;
    if (!mono)
        pal_n = build_palette(frames, nframes, w, h, pal_entries);

    FILE *f = fopen(out, "w");
    if (!f) {
        fprintf(stderr, "gif2aascii: cannot write %s\n", out);
        return 1;
    }
    fprintf(f, "aascii %d\n", mono ? 1 : 2);
    fprintf(f, "width %d\n", w);
    fprintf(f, "height %d\n", h);
    fprintf(f, "frames %d\n", nframes);
    fprintf(f, "fps %.2f\n", (double)fps);
    if (!mono) {
        fputs("palette", f);
        for (int i = 0; i < pal_n; i++)
            fprintf(f, " %02x%02x%02x", pal_entries[i].r, pal_entries[i].g,
                    pal_entries[i].b);
        fputc('\n', f);
    }
    fputc('\n', f);

    for (int fi = 0; fi < nframes; fi++) {
        for (int ry = 0; ry < h; ry++) {
            for (int cx = 0; cx < w; cx++) {
                ACell *cell = &frames[fi][(size_t)ry * w + cx];
                if (!mono) {
                    int idx = nearest_color(pal_entries, pal_n, cell->color);
                    fputc(color_char(idx), f);
                }
                char enc[8];
                int el = utf8_encode(cell->cp, enc);
                fwrite(enc, 1, (size_t)el, f);
            }
            fputc('\n', f);
        }
    }
    fclose(f);
    for (int fi = 0; fi < nframes; fi++)
        free(frames[fi]);
    free(frames);
    fprintf(stderr,
            "gif2aascii: %s -> %s (%dx%d, %d frames, %.1f fps, %d colors)%s\n",
            in, out, w, h, nframes, (double)fps, pal_n,
            mono ? " [mono]" : "");
    return 0;
}
