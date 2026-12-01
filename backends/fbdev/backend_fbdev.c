#include "cterm/backend.h"
#include "soft_render.h"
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
    CtSoftRenderer sr = {.canvas = f->canvas, .w = f->w, .h = f->h,
                        .have_mouse = f->have_mouse, .mx = f->mx,
                        .my = f->my};
  ct_soft_render(&sr, be->font, scene);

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
