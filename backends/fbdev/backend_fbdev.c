#include "cterm/backend.h"
#include "input/linux_input.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define FB_EVQ_CAP 256

typedef struct {
    int fd;
    uint8_t *fb;
    size_t fb_size;
    struct fb_fix_screeninfo fix;
    struct fb_var_screeninfo var;
    int w, h;
    uint32_t *canvas;

    int mx, my;
    bool have_mouse;
    CtLinuxInput *input;

    CtInputEvent q[FB_EVQ_CAP];
    int qh, qt, qc;
    bool resize_pending;

    int clip_x0, clip_y0, clip_x1, clip_y1;

    int console_handle;
    bool dump;
    char *dump_path;
    uint64_t dump_start;
    uint64_t dump_delay;
    bool dump_done;

    bool initialized;
} Fb;

static void qpush(Fb *f, const CtInputEvent *ev)
{
    if (f->qc >= FB_EVQ_CAP)
        return;
    f->q[f->qt] = *ev;
    f->qt = (f->qt + 1) % FB_EVQ_CAP;
    f->qc++;
}

static int qpop(Fb *f, CtInputEvent *out)
{
    if (f->qc <= 0)
        return 0;
    *out = f->q[f->qh];
    f->qh = (f->qh + 1) % FB_EVQ_CAP;
    f->qc--;
    return 1;
}

static inline uint32_t blend_rgb(uint32_t dst, uint8_t r, uint8_t g, uint8_t b,
                                 uint8_t a)
{
    if (a == 0)
        return dst;
    if (a == 255)
        return ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
    uint32_t ia = 255u - a;
    uint32_t dr = (dst >> 16) & 0xFF, dg = (dst >> 8) & 0xFF, db = dst & 0xFF;
    dr = ((uint32_t)r * a + dr * ia + 127) / 255;
    dg = ((uint32_t)g * a + dg * ia + 127) / 255;
    db = ((uint32_t)b * a + db * ia + 127) / 255;
    return (dr << 16) | (dg << 8) | db;
}

static void set_clip(Fb *f, int x0, int y0, int x1, int y1)
{
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > f->w) x1 = f->w;
    if (y1 > f->h) y1 = f->h;
    f->clip_x0 = x0;
    f->clip_y0 = y0;
    f->clip_x1 = x1;
    f->clip_y1 = y1;
}

static void fill_rect(Fb *f, CtRect rc, CtColor c)
{
    if (c.a == 0)
        return;
    int x0 = (int)floorf(rc.x);
    int y0 = (int)floorf(rc.y);
    int x1 = (int)ceilf(rc.x + rc.w);
    int y1 = (int)ceilf(rc.y + rc.h);
    if (x0 < f->clip_x0) x0 = f->clip_x0;
    if (y0 < f->clip_y0) y0 = f->clip_y0;
    if (x1 > f->clip_x1) x1 = f->clip_x1;
    if (y1 > f->clip_y1) y1 = f->clip_y1;
    if (x1 <= x0 || y1 <= y0)
        return;

    uint32_t rgb = ((uint32_t)c.r << 16) | ((uint32_t)c.g << 8) | c.b;
    for (int y = y0; y < y1; y++) {
        uint32_t *row = f->canvas + (size_t)y * (size_t)f->w;
        if (c.a == 255) {
            for (int x = x0; x < x1; x++)
                row[x] = rgb;
        } else {
            for (int x = x0; x < x1; x++)
                row[x] = blend_rgb(row[x], c.r, c.g, c.b, c.a);
        }
    }
}

static void draw_glyph(Fb *f, CtFont *font, const CtFontMetrics *m, CtRect rc,
                       uint32_t cp, CtColor color, bool bold, bool italic)
{
    if (!font)
        return;
    const CtGlyph *g = ct_font_glyph(font, cp, bold, italic);
    if (!g || !g->bitmap || g->w <= 0 || g->h <= 0)
        return;
    int gx = (int)floorf(rc.x + (rc.w - (float)g->advance) * 0.5f +
                         (float)g->bearing_x);
    int gy = (int)floorf(rc.y + (float)m->baseline - (float)g->bearing_y);

    for (int y = 0; y < g->h; y++) {
        int py = gy + y;
        if (py < f->clip_y0 || py >= f->clip_y1)
            continue;
        uint32_t *row = f->canvas + (size_t)py * (size_t)f->w;
        const uint8_t *src = g->bitmap + (size_t)y * (size_t)g->w;
        for (int x = 0; x < g->w; x++) {
            int px = gx + x;
            if (px < f->clip_x0 || px >= f->clip_x1)
                continue;
            uint32_t a = ((uint32_t)src[x] * color.a + 127) / 255;
            if (a)
                row[px] = blend_rgb(row[px], color.r, color.g, color.b,
                                    (uint8_t)a);
        }
    }
}

static void draw_image(Fb *f, const CtDrawCmd *c)
{
    if (!c->rgba || c->img_w <= 0 || c->img_h <= 0 ||
        c->rect.w < 1.0f || c->rect.h < 1.0f)
        return;
    int x0 = (int)floorf(c->rect.x);
    int y0 = (int)floorf(c->rect.y);
    int x1 = (int)ceilf(c->rect.x + c->rect.w);
    int y1 = (int)ceilf(c->rect.y + c->rect.h);
    if (x0 < f->clip_x0) x0 = f->clip_x0;
    if (y0 < f->clip_y0) y0 = f->clip_y0;
    if (x1 > f->clip_x1) x1 = f->clip_x1;
    if (y1 > f->clip_y1) y1 = f->clip_y1;
    if (x1 <= x0 || y1 <= y0)
        return;

    float sxr = (float)c->img_w / c->rect.w;
    float syr = (float)c->img_h / c->rect.h;
    for (int y = y0; y < y1; y++) {
        int sy = (int)(((float)y - c->rect.y) * syr);
        if (sy < 0) sy = 0;
        if (sy >= c->img_h) sy = c->img_h - 1;
        const uint8_t *src = c->rgba + (size_t)sy * (size_t)c->img_w * 4;
        uint32_t *row = f->canvas + (size_t)y * (size_t)f->w;
        for (int x = x0; x < x1; x++) {
            int sx = (int)(((float)x - c->rect.x) * sxr);
            if (sx < 0) sx = 0;
            if (sx >= c->img_w) sx = c->img_w - 1;
            const uint8_t *p = src + (size_t)sx * 4;
            if (p[3])
                row[x] = blend_rgb(row[x], p[0], p[1], p[2], p[3]);
        }
    }
}

static void render_scene(Fb *f, CtFont *font, const CtScene *scene)
{
    uint8_t ca = scene->clear.a;
    uint32_t base = ((uint32_t)(scene->clear.r * ca / 255) << 16) |
                    ((uint32_t)(scene->clear.g * ca / 255) << 8) |
                    (uint32_t)(scene->clear.b * ca / 255);
    size_t total = (size_t)f->w * (size_t)f->h;
    for (size_t i = 0; i < total; i++)
        f->canvas[i] = base;

    set_clip(f, 0, 0, f->w, f->h);

    for (int i = 0; i < scene->len; i++) {
        const CtDrawCmd *c = &scene->cmds[i];
        switch (c->type) {
        case CT_DRAW_CLIP:
            set_clip(f, (int)floorf(c->rect.x), (int)floorf(c->rect.y),
                     (int)ceilf(c->rect.x + c->rect.w),
                     (int)ceilf(c->rect.y + c->rect.h));
            break;
        case CT_DRAW_RECT:
            fill_rect(f, c->rect, c->color);
            break;
        case CT_DRAW_GLYPH: {
            CtFont *gf = c->font ? (CtFont *)c->font : font;
            const CtFontMetrics *m = gf ? ct_font_metrics(gf) : NULL;
            if (m)
                draw_glyph(f, gf, m, c->rect, c->cp, c->color,
                           c->bold, c->italic);
            break;
        }
        case CT_DRAW_IMAGE:
            draw_image(f, c);
            break;
        }
    }

    set_clip(f, 0, 0, f->w, f->h);
    if (f->have_mouse) {
        int x = f->mx, y = f->my;
        for (int i = 0; i < 11; i++) {
            int len = i < 6 ? i + 1 : 11 - i;
            for (int j = 0; j < len; j++) {
                int px = x + j, py = y + i;
                if (px >= 0 && px < f->w && py >= 0 && py < f->h)
                    f->canvas[(size_t)py * (size_t)f->w + (size_t)px] = 0xFFFFFF;
            }
        }
    }
}

static inline uint32_t pack_channel(int v, int len, int off)
{
    if (len <= 0)
        return 0;
    if (len > 8)
        len = 8;
    return ((uint32_t)(v >> (8 - len))) << off;
}

static void blit(Fb *f)
{
    int bpp = (int)f->var.bits_per_pixel;
    for (int y = 0; y < f->h; y++) {
        uint8_t *row = f->fb + (size_t)y * f->fix.line_length;
        const uint32_t *src = f->canvas + (size_t)y * (size_t)f->w;
        if (bpp == 32) {
            uint32_t *dst = (uint32_t *)row;
            for (int x = 0; x < f->w; x++) {
                uint32_t p = src[x];
                uint32_t v = pack_channel((int)((p >> 16) & 0xFF),
                                          f->var.red.length, f->var.red.offset) |
                             pack_channel((int)((p >> 8) & 0xFF),
                                          f->var.green.length, f->var.green.offset) |
                             pack_channel((int)(p & 0xFF),
                                          f->var.blue.length, f->var.blue.offset);
                if (f->var.transp.length > 0)
                    v |= pack_channel(0xFF, f->var.transp.length,
                                      f->var.transp.offset);
                dst[x] = v;
            }
        } else if (bpp == 16) {
            uint16_t *dst = (uint16_t *)row;
            for (int x = 0; x < f->w; x++) {
                uint32_t p = src[x];
                uint16_t v = (uint16_t)(pack_channel((int)((p >> 16) & 0xFF),
                                                     f->var.red.length, f->var.red.offset) |
                                        pack_channel((int)((p >> 8) & 0xFF),
                                                     f->var.green.length, f->var.green.offset) |
                                        pack_channel((int)(p & 0xFF),
                                                     f->var.blue.length, f->var.blue.offset));
                dst[x] = v;
            }
        } else if (bpp == 24) {
            for (int x = 0; x < f->w; x++) {
                uint32_t p = src[x];
                row[x * 3 + 0] = (uint8_t)(p & 0xFF);
                row[x * 3 + 1] = (uint8_t)((p >> 8) & 0xFF);
                row[x * 3 + 2] = (uint8_t)((p >> 16) & 0xFF);
            }
        }
    }
}

static bool write_bmp(const char *path, const uint32_t *px, int w, int h)
{
    FILE *fp = fopen(path, "wb");
    if (!fp)
        return false;
    int row_bytes = w * 3;
    int pad = (4 - (row_bytes % 4)) % 4;
    int data_size = (row_bytes + pad) * h;
    uint8_t hdr[54] = {0};
    hdr[0] = 'B';
    hdr[1] = 'M';
    uint32_t fsize = 54 + (uint32_t)data_size;
    memcpy(hdr + 2, &fsize, 4);
    uint32_t off = 54;
    memcpy(hdr + 10, &off, 4);
    uint32_t ih = 40;
    memcpy(hdr + 14, &ih, 4);
    int32_t iw = w, ihh = h;
    memcpy(hdr + 18, &iw, 4);
    memcpy(hdr + 22, &ihh, 4);
    uint16_t planes = 1, bpp = 24;
    memcpy(hdr + 26, &planes, 2);
    memcpy(hdr + 28, &bpp, 2);
    uint32_t dsize = (uint32_t)data_size;
    memcpy(hdr + 34, &dsize, 4);
    fwrite(hdr, 1, sizeof hdr, fp);

    uint8_t *line = malloc((size_t)row_bytes + (size_t)pad);
    if (!line) {
        fclose(fp);
        return false;
    }
    memset(line, 0, (size_t)row_bytes + (size_t)pad);
    for (int y = h - 1; y >= 0; y--) {
        const uint32_t *src = px + (size_t)y * (size_t)w;
        for (int x = 0; x < w; x++) {
            uint32_t p = src[x];
            line[x * 3 + 0] = (uint8_t)(p & 0xFF);
            line[x * 3 + 1] = (uint8_t)((p >> 8) & 0xFF);
            line[x * 3 + 2] = (uint8_t)((p >> 16) & 0xFF);
        }
        fwrite(line, 1, (size_t)row_bytes + (size_t)pad, fp);
    }
    free(line);
    fclose(fp);
    return true;
}













static bool fb_init(CtBackend *be, const CtConfig *cfg, char *err, size_t errsz)
{
    Fb *f = calloc(1, sizeof *f);
    if (!f) {
        snprintf(err, errsz, "out of memory");
        return false;
    }
    be->impl = f;
    be->scale = cfg->display_scale > 0.0f ? cfg->display_scale : 1.0f;
    f->fd = -1;
    f->console_handle = -1;

    const char *dump = getenv("CTERM_FBDEV_DUMP");
    if (dump && *dump) {
        f->dump = true;
        f->dump_path = strdup(dump);
        f->dump_start = ct_now_ms();
        const char *delay = getenv("CTERM_FBDEV_DUMP_DELAY_MS");
        f->dump_delay = delay ? strtoull(delay, NULL, 10) : 500;
        f->w = cfg->width;
        f->h = cfg->height;
    } else {
        if ((getenv("DISPLAY") || getenv("WAYLAND_DISPLAY")) &&
            !getenv("CTERM_FBDEV_FORCE")) {
            snprintf(err, errsz,
                     "refusing fbdev inside a graphical session; "
                     "run from a TTY or set CTERM_FBDEV_FORCE=1");
            return false;
        }

        const char *fb_path = "/dev/fb0";
        if (cfg->display_device[0] &&
            strcasecmp(cfg->display_device, "auto") != 0 &&
            strncmp(cfg->display_device, "/dev/fb", 7) == 0)
            fb_path = cfg->display_device;
        f->fd = open(fb_path, O_RDWR | O_CLOEXEC);
        if (f->fd < 0) {
            snprintf(err, errsz, "cannot open %s: %s", fb_path,
                     strerror(errno));
            return false;
        }
        if (ioctl(f->fd, FBIOGET_FSCREENINFO, &f->fix) < 0 ||
            ioctl(f->fd, FBIOGET_VSCREENINFO, &f->var) < 0) {
            snprintf(err, errsz, "fb ioctl failed: %s", strerror(errno));
            return false;
        }
        f->w = (int)f->var.xres;
        f->h = (int)f->var.yres;
        int bpp = (int)f->var.bits_per_pixel;
        if (bpp != 16 && bpp != 24 && bpp != 32) {
            snprintf(err, errsz, "unsupported framebuffer depth %d", bpp);
            return false;
        }
        f->fb_size = f->fix.smem_len;
        if (f->fb_size == 0)
            f->fb_size = (size_t)f->fix.line_length * (size_t)f->h;
        f->fb = mmap(NULL, f->fb_size, PROT_READ | PROT_WRITE, MAP_SHARED,
                     f->fd, 0);
        if (f->fb == MAP_FAILED) {
            f->fb = NULL;
            snprintf(err, errsz, "cannot mmap framebuffer: %s", strerror(errno));
            return false;
        }

        f->console_handle = ct_linux_console_graphics_enter();
        f->input = ct_linux_input_create(f->w, f->h, err, errsz);
        if (!f->input)
            return false;
        CT_LOG("fbdev: %s %dx%d %dbpp line=%d", fb_path, f->w, f->h, bpp,
               (int)f->fix.line_length);
    }

    if (f->w <= 0 || f->h <= 0) {
        snprintf(err, errsz, "invalid framebuffer size");
        return false;
    }
    f->canvas = calloc((size_t)f->w * (size_t)f->h, sizeof *f->canvas);
    if (!f->canvas) {
        snprintf(err, errsz, "out of memory");
        return false;
    }
    f->mx = f->w / 2;
    f->my = f->h / 2;
    f->resize_pending = true;
    f->initialized = true;
    return true;
}

static void fb_shutdown(CtBackend *be)
{
    Fb *f = be->impl;
    if (!f)
        return;
    if (f->fb)
        munmap(f->fb, f->fb_size);
    if (f->fd >= 0)
        close(f->fd);
    ct_linux_input_destroy(f->input);
    ct_linux_console_graphics_leave(f->console_handle);
    free(f->canvas);
    free(f->dump_path);
    free(f);
    be->impl = NULL;
}

static void fb_wait(CtBackend *be, int timeout_ms)
{
    Fb *f = be->impl;
    if (!f)
        return;
    if (!f->input) {
        poll(NULL, 0, timeout_ms);
        return;
    }
    ct_linux_input_wait(f->input, timeout_ms);
    f->have_mouse = ct_linux_input_pointer(f->input, &f->mx, &f->my);
}




static int fb_poll_input(CtBackend *be, CtInputEvent *out, int max)
{
    Fb *f = be->impl;
    if (!f)
        return 0;
    int n = 0;
    if (f->input)
        n = ct_linux_input_poll(f->input, out, max);
    while (n < max && qpop(f, &out[n]))
        n++;
    return n;
}

static bool fb_take_resize(CtBackend *be, int *w, int *h)
{
    Fb *f = be->impl;
    if (!f || !f->resize_pending)
        return false;
    f->resize_pending = false;
    *w = f->w;
    *h = f->h;
    return true;
}

static void fb_present(CtBackend *be, const CtScene *scene)
{
    Fb *f = be->impl;
    if (!f || !f->canvas)
        return;
    render_scene(f, be->font, scene);

    if (f->dump) {
        if (!f->dump_done && ct_now_ms() - f->dump_start >= f->dump_delay) {
            f->dump_done = true;
            if (write_bmp(f->dump_path, f->canvas, f->w, f->h))
                CT_LOG("fbdev dump saved: %s", f->dump_path);
            else
                CT_WARN("fbdev dump failed: %s", f->dump_path);
            CtInputEvent quit;
            memset(&quit, 0, sizeof quit);
            quit.type = CT_INPUT_QUIT;
            qpush(f, &quit);
        }
        return;
    }
    blit(f);
}

static void fb_set_title(CtBackend *be, const char *title)
{
    (void)be;
    (void)title;
}

static void fb_set_opacity(CtBackend *be, float opacity)
{
    (void)be;
    (void)opacity;
}

static void fb_bell(CtBackend *be)
{
    (void)be;
    fputc('\a', stderr);
}

static bool fb_clipboard_get(CtBackend *be, char *buf, size_t cap)
{
    (void)be;
    (void)buf;
    (void)cap;
    return false;
}

static bool fb_clipboard_set(CtBackend *be, const char *text)
{
    (void)be;
    (void)text;
    return false;
}

static void fb_set_cursor(CtBackend *be, CtCursorKind kind)
{
    (void)be;
    (void)kind;
}

static void fb_capture_mouse(CtBackend *be, bool enabled)
{
    (void)be;
    (void)enabled;
}

static void fb_font_changed(CtBackend *be)
{
    (void)be;
}

CtBackend *ct_backend_fbdev_new(void)
{
    CtBackend *be = calloc(1, sizeof *be);
    if (!be)
        return NULL;
    be->name = "fbdev";
    be->present_interval = 1.0f / 6.0f;
    be->min_interval = 1.0f / 30.0f;
  be->own_input = true;
    be->init = fb_init;
    be->shutdown = fb_shutdown;
    be->wait = fb_wait;
    be->poll_input = fb_poll_input;
    be->take_resize = fb_take_resize;
    be->present = fb_present;
    be->set_title = fb_set_title;
    be->set_opacity = fb_set_opacity;
    be->bell = fb_bell;
    be->clipboard_get = fb_clipboard_get;
    be->clipboard_set = fb_clipboard_set;
    be->set_cursor = fb_set_cursor;
    be->capture_mouse = fb_capture_mouse;
    be->font_changed = fb_font_changed;
    return be;
}
