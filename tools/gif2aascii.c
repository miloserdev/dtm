/*
 * gif2aascii — convert an animated GIF into a .aascii (animated ASCII) file.
 *
 * .aascii v1 format (UTF-8 text):
 *
 *   aascii 1
 *   width <cols>
 *   height <rows>
 *   frames <count>
 *   fps <frames per second>
 *   <blank line>
 *   <frames lines of <height> rows, each <width> characters>
 *
 * Usage: gif2aascii [-w cols] [-h rows] [-r ramp] input.gif output.aascii
 * Defaults: cols 100, rows derived from the GIF aspect (terminal cells are
 * roughly twice as tall as wide), ramp " .:-=+*#%@".
 */
#include <gif_lib.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    unsigned char r, g, b;
} Rgb;

static void usage(const char *prog)
{
    fprintf(stderr,
            "usage: %s [-w cols] [-h rows] [-r ramp] input.gif output.aascii\n",
            prog);
}

/* composite GIF frames (handles offsets, transparency, disposal) */
static bool render_gif(const char *path, int cols, int rows, const char *ramp,
                       char ***frames_out, int *nframes_out, float *fps_out)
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
    char **frames = calloc((size_t)gif->ImageCount, sizeof *frames);
    if (!canvas || !prev_disposal || !frames) {
        DGifCloseFile(gif, NULL);
        return false;
    }

    const int ramp_len = (int)strlen(ramp);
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
        int disposal = gcb.DisposalMode;
        int tcolor = gcb.TransparentColor;

        /* undo the previous frame's disposal before drawing this one */
        if (i > 0) {
            int pd = prev_disposal[i - 1];
            if (pd == DISPOSE_BACKGROUND) {
                int l = prev_left[i - 1], t = prev_top[i - 1];
                int w = prev_w[i - 1], h = prev_h[i - 1];
                for (int y = 0; y < h; y++)
                    for (int x = 0; x < w; x++) {
                        int px = l + x, py = t + y;
                        if (px >= 0 && py >= 0 && px < gw && py < gh)
                            canvas[(size_t)py * gw + px] =
                                (Rgb){0, 0, 0};
                    }
            }
        }
        prev_disposal[i] = disposal;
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
                if (idx == tcolor)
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

        /* downsample the composed canvas into the ASCII grid */
        size_t fsz = (size_t)rows * ((size_t)cols + 1) + 1;
        char *frame = malloc(fsz);
        if (!frame)
            break;
        size_t off = 0;
        for (int ry = 0; ry < rows; ry++) {
            for (int cx = 0; cx < cols; cx++) {
                int sx = cx * gw / cols;
                int sy = ry * gh / rows;
                Rgb c = canvas[(size_t)sy * gw + sx];
                int lum = (c.r * 299 + c.g * 587 + c.b * 114) / 1000;
                int ri = lum * (ramp_len - 1) / 255;
                if (ri < 0)
                    ri = 0;
                if (ri >= ramp_len)
                    ri = ramp_len - 1;
                frame[off++] = ramp[ri];
            }
            frame[off++] = '\n';
        }
        frame[off] = '\0';
        frames[total_frames++] = frame;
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

    free(canvas);
    free(prev_disposal);
    free(prev_left);
    free(prev_top);
    free(prev_w);
    free(prev_h);
    DGifCloseFile(gif, NULL);
    return total_frames > 0;
}

int main(int argc, char **argv)
{
    int cols = 0, rows = 0;
    const char *ramp = " .:-=+*#%@";
    int opt;
    while ((opt = getopt(argc, argv, "w:h:r:")) != -1) {
        switch (opt) {
        case 'w': cols = atoi(optarg); break;
        case 'h': rows = atoi(optarg); break;
        case 'r': ramp = optarg; break;
        default: usage(argv[0]); return 2;
        }
    }
    if (optind + 2 != argc) {
        usage(argv[0]);
        return 2;
    }
    const char *in = argv[optind], *out = argv[optind + 1];

    char **frames = NULL;
    int nframes = 0;
    float fps = 10.0f;
    if (!render_gif(in, cols, rows, ramp, &frames, &nframes, &fps))
        return 1;

    /* width/height were derived inside render_gif; recover them from a frame */
    int h = 0;
    const char *p = frames[0];
    while (*p) {
        if (*p == '\n')
            h++;
        p++;
    }
    int w = 0;
    for (p = frames[0]; *p && *p != '\n'; p++)
        w++;

    FILE *f = fopen(out, "w");
    if (!f) {
        fprintf(stderr, "gif2aascii: cannot write %s\n", out);
        return 1;
    }
    fprintf(f, "aascii 1\n");
    fprintf(f, "width %d\n", w);
    fprintf(f, "height %d\n", h);
    fprintf(f, "frames %d\n", nframes);
    fprintf(f, "fps %.2f\n", (double)fps);
    fprintf(f, "\n");
    for (int i = 0; i < nframes; i++) {
        fputs(frames[i], f);
        free(frames[i]);
    }
    fclose(f);
    free(frames);
    fprintf(stderr, "gif2aascii: %s -> %s (%dx%d, %d frames, %.1f fps)\n", in,
            out, w, h, nframes, (double)fps);
    return 0;
}
