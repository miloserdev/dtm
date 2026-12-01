#include "cterm/backend.h"
#include "input/linux_input.h"

#include <errno.h>
#include <fcntl.h>
#include <dirent.h>
#include <drm_fourcc.h>
#include <linux/fb.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

#define FB_EVQ_CAP 256

typedef struct {
    int fd;
    uint8_t *fb;
    size_t fb_size;
    struct fb_fix_screeninfo fix;
    struct fb_var_screeninfo var;
    int w, h;
    uint32_t *canvas;
    uint32_t crtc_id, conn_id;
    uint32_t fb_id[2], dumb_handle[2], dumb_pitch[2], dumb_size[2];
    uint8_t *dumb_map[2];
    int front;
    bool flip_pending;
    drmModeModeInfo mode;
    drmModeCrtc *saved_crtc;
    bool drm_master;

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














static const char *drm_conn_name(uint32_t type, uint32_t id_id, char *out,
                                 size_t cap)
{
  const char *name = drmModeGetConnectorTypeName(type);
  snprintf(out, cap, "%s-%u", name ? name : "CONN", id_id);
  return out;
}

static const drmModeModeInfo *drm_preferred_mode(const drmModeConnector *c)
{
  if (!c || c->count_modes <= 0)
    return NULL;
  for (int i = 0; i < c->count_modes; i++)
    if (c->modes[i].type & DRM_MODE_TYPE_PREFERRED)
      return &c->modes[i];
  return &c->modes[0];
}

static bool drm_mode_parse(const char *spec, int *w, int *h, int *refresh)
{
  *w = *h = 0;
  *refresh = 0;
  if (!spec || !*spec)
    return false;
  char tail[32] = {0};
  if (sscanf(spec, "%dx%d@%d%31s", w, h, refresh, tail) >= 3 &&
      tail[0] == '\0')
    return true;
  tail[0] = '\0';
  if (sscanf(spec, "%dx%d%31s", w, h, tail) >= 2 && tail[0] == '\0')
    return true;
  return false;
}

static bool drm_choose_mode(const drmModeConnector *c, const char *spec,
                            drmModeModeInfo *out, char *err, size_t errsz)
{
  if (!c || c->count_modes <= 0)
    return false;
  const drmModeModeInfo *pref = drm_preferred_mode(c);
  if (!spec || !*spec || strcasecmp(spec, "preferred") == 0 ||
      strcasecmp(spec, "native") == 0) {
    *out = *pref;
    return true;
  }
  if (strcasecmp(spec, "max") == 0) {
    const drmModeModeInfo *best = pref;
    for (int i = 0; i < c->count_modes; i++) {
      const drmModeModeInfo *m = &c->modes[i];
      long area = (long)m->hdisplay * m->vdisplay;
      long best_area = (long)best->hdisplay * best->vdisplay;
      if (area > best_area ||
          (area == best_area && m->vrefresh > best->vrefresh))
        best = m;
    }
    *out = *best;
    return true;
  }
  int w, h, refresh;
  if (!drm_mode_parse(spec, &w, &h, &refresh)) {
    snprintf(err, errsz, "invalid display mode '%s'", spec);
    return false;
  }
  const drmModeModeInfo *best = NULL;
  for (int i = 0; i < c->count_modes; i++) {
    const drmModeModeInfo *m = &c->modes[i];
    if (m->hdisplay != w || m->vdisplay != h)
      continue;
    if (refresh > 0 && abs((int)m->vrefresh - refresh) > 1)
      continue;
    if (!best || m->vrefresh > best->vrefresh)
      best = m;
  }
  if (!best) {
    snprintf(err, errsz, "mode %s is not available on this connector", spec);
    return false;
  }
  *out = *best;
  return true;
}

static bool drm_find_target(const CtConfig *cfg, char *card, size_t card_cap,
                            uint32_t *conn_id, char *conn_name,
                            size_t name_cap, char *err, size_t errsz)
{
  int best_score = -1;
  bool explicit_conn = cfg->display_connector[0] &&
                       strcasecmp(cfg->display_connector, "auto") != 0;
  bool explicit_card = cfg->display_device[0] &&
                       strcasecmp(cfg->display_device, "auto") != 0;
  for (int i = 0; i < 16; i++) {
    char path[64];
    if (explicit_card)
      snprintf(path, sizeof path, "%s", cfg->display_device);
    else
      snprintf(path, sizeof path, "/dev/dri/card%d", i);
    int fd = open(path, O_RDWR | O_CLOEXEC);
    if (fd < 0)
      continue;
    drmModeRes *res = drmModeGetResources(fd);
    if (!res) {
      close(fd);
      if (explicit_card)
        break;
      continue;
    }
    for (int j = 0; j < res->count_connectors; j++) {
      drmModeConnector *c = drmModeGetConnector(fd, res->connectors[j]);
      if (!c)
        continue;
      if (c->connection == DRM_MODE_CONNECTED && c->count_modes > 0) {
        char name[64];
        drm_conn_name(c->connector_type, c->connector_type_id, name,
                      sizeof name);
        bool match = explicit_conn &&
                     strcasecmp(name, cfg->display_connector) == 0;
        const drmModeModeInfo *pm = drm_preferred_mode(c);
        int score = pm ? pm->hdisplay * pm->vdisplay : 0;
        if ((explicit_conn && match) || (!explicit_conn && score > best_score)) {
          best_score = score;
          snprintf(card, card_cap, "%s", path);
          *conn_id = c->connector_id;
          snprintf(conn_name, name_cap, "%s", name);
        }
      }
      drmModeFreeConnector(c);
    }
    drmModeFreeResources(res);
    close(fd);
    if (explicit_card || (explicit_conn && best_score >= 0))
      break;
  }
  if (best_score < 0) {
    snprintf(err, errsz,
             "no connected DRM connector found%s%s; use --list-displays",
             explicit_conn ? " for " : "",
             explicit_conn ? cfg->display_connector : "");
    return false;
  }
  return true;
}

static bool drm_create_dumb(Fb *f, int idx, int w, int h,
                            char *err, size_t errsz)
{
  struct drm_mode_create_dumb req = {
      .width = (uint32_t)w, .height = (uint32_t)h, .bpp = 32};
  if (drmIoctl(f->fd, DRM_IOCTL_MODE_CREATE_DUMB, &req) < 0) {
    snprintf(err, errsz, "DRM create dumb failed: %s", strerror(errno));
    return false;
  }
  f->dumb_handle[idx] = req.handle;
  f->dumb_pitch[idx] = req.pitch;
  f->dumb_size[idx] = req.size;
  if (drmModeAddFB(f->fd, (uint32_t)w, (uint32_t)h, 24, 32, req.pitch,
                   req.handle, &f->fb_id[idx]) < 0) {
    snprintf(err, errsz, "DRM add framebuffer failed: %s", strerror(errno));
    return false;
  }
  struct drm_mode_map_dumb map = {.handle = req.handle};
  if (drmIoctl(f->fd, DRM_IOCTL_MODE_MAP_DUMB, &map) < 0) {
    snprintf(err, errsz, "DRM map dumb failed: %s", strerror(errno));
    return false;
  }
  f->dumb_map[idx] = mmap(NULL, req.size, PROT_READ | PROT_WRITE,
                          MAP_SHARED, f->fd, map.offset);
  if (f->dumb_map[idx] == MAP_FAILED) {
    f->dumb_map[idx] = NULL;
    snprintf(err, errsz, "DRM dumb mmap failed: %s", strerror(errno));
    return false;
  }
  return true;
}

static void drm_page_flip_done(int fd, unsigned seq, unsigned sec,
                               unsigned usec, void *data)
{
  (void)fd; (void)seq; (void)sec; (void)usec;
  Fb *f = data;
  f->flip_pending = false;
}

static void drm_wait_flip(Fb *f)
{
  if (!f->flip_pending)
    return;
  drmEventContext ev = {0};
  ev.version = DRM_EVENT_CONTEXT_VERSION;
  ev.page_flip_handler = drm_page_flip_done;
  for (int i = 0; i < 20 && f->flip_pending; i++) {
    struct pollfd p = {.fd = f->fd, .events = POLLIN, .revents = 0};
    int r = poll(&p, 1, 5);
    if (r < 0 && errno == EINTR)
      continue;
    if (r <= 0)
      break;
    drmHandleEvent(f->fd, &ev);
  }
  if (f->flip_pending)
    CT_WARN("drm: page flip event timeout");
  f->flip_pending = false;
}

static void drm_copy_frame(Fb *f, int idx)
{
  for (int y = 0; y < f->h; y++)
    memcpy(f->dumb_map[idx] + (size_t)y * f->dumb_pitch[idx],
           f->canvas + (size_t)y * f->w, (size_t)f->w * sizeof(uint32_t));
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

  char card[64], cname[64];
  uint32_t conn_id = 0;
  if (!drm_find_target(cfg, card, sizeof card, &conn_id, cname,
                       sizeof cname, err, errsz))
    return false;

  f->fd = open(card, O_RDWR | O_CLOEXEC);
  if (f->fd < 0) {
    snprintf(err, errsz, "cannot open %s: %s", card, strerror(errno));
    return false;
  }
  if (drmSetMaster(f->fd) < 0) {
    snprintf(err, errsz,
             "cannot become DRM master on %s: %s (run from a TTY)",
             card, strerror(errno));
    return false;
  }
  f->drm_master = true;

  drmModeRes *res = drmModeGetResources(f->fd);
  drmModeConnector *conn = NULL;
  if (res) {
    for (int i = 0; i < res->count_connectors && !conn; i++)
      if (res->connectors[i] == conn_id)
        conn = drmModeGetConnector(f->fd, conn_id);
  }
  if (!res || !conn) {
    snprintf(err, errsz, "cannot read DRM connector %s", cname);
    if (res) drmModeFreeResources(res);
    return false;
  }
  drmModeModeInfo mode;
  if (!drm_choose_mode(conn, cfg->display_mode, &mode, err, errsz)) {
    drmModeFreeConnector(conn);
    drmModeFreeResources(res);
    return false;
  }

  drmModeEncoder *enc = NULL;
  if (conn->encoder_id)
    enc = drmModeGetEncoder(f->fd, conn->encoder_id);
  if (!enc) {
    for (int i = 0; i < conn->count_encoders && !enc; i++) {
      drmModeEncoder *e = drmModeGetEncoder(f->fd, conn->encoders[i]);
      if (e)
        enc = e;
    }
  }
  if (!enc) {
    for (int i = 0; i < res->count_encoders && !enc; i++)
      enc = drmModeGetEncoder(f->fd, res->encoders[i]);
  }
  if (!enc) {
    snprintf(err, errsz, "no DRM encoder for connector %s", cname);
    drmModeFreeConnector(conn);
    drmModeFreeResources(res);
    return false;
  }
  uint32_t crtc_id = enc->crtc_id;
  if (!crtc_id) {
    for (int i = 0; i < res->count_crtcs; i++) {
      if (enc->possible_crtcs & (1u << i)) {
        crtc_id = res->crtcs[i];
        break;
      }
    }
  }
  drmModeFreeEncoder(enc);
  if (!crtc_id) {
    snprintf(err, errsz, "no DRM CRTC for connector %s", cname);
    drmModeFreeConnector(conn);
    drmModeFreeResources(res);
    return false;
  }

  f->w = mode.hdisplay;
  f->h = mode.vdisplay;
  f->crtc_id = crtc_id;
  f->conn_id = conn_id;
  f->mode = mode;
  f->saved_crtc = drmModeGetCrtc(f->fd, crtc_id);
  f->canvas = calloc((size_t)f->w * (size_t)f->h, sizeof *f->canvas);
  if (!f->canvas) {
    snprintf(err, errsz, "out of memory");
    drmModeFreeConnector(conn);
    drmModeFreeResources(res);
    return false;
  }
  for (int i = 0; i < 2; i++) {
    if (!drm_create_dumb(f, i, f->w, f->h, err, errsz)) {
      drmModeFreeConnector(conn);
      drmModeFreeResources(res);
      return false;
    }
  }
  if (drmModeSetCrtc(f->fd, crtc_id, f->fb_id[0], 0, 0, &conn_id, 1,
                     &mode) < 0) {
    snprintf(err, errsz, "DRM set CRTC failed: %s", strerror(errno));
    drmModeFreeConnector(conn);
    drmModeFreeResources(res);
    return false;
  }
  f->front = 0;
  drmModeSetCursor(f->fd, crtc_id, 0, 0, 0);
  CT_LOG("drm: %s %s %dx%d@%d", card, cname, mode.hdisplay, mode.vdisplay,
         mode.vrefresh);
  drmModeFreeConnector(conn);
  drmModeFreeResources(res);

  f->console_handle = ct_linux_console_graphics_enter();
  f->input = ct_linux_input_create(f->w, f->h, err, errsz);
  if (!f->input)
    return false;

  const char *dump = getenv("CTERM_DRM_DUMP");
  if (dump && *dump) {
    f->dump = true;
    f->dump_path = strdup(dump);
    f->dump_start = ct_now_ms();
    const char *delay = getenv("CTERM_DRM_DUMP_DELAY_MS");
    f->dump_delay = delay ? strtoull(delay, NULL, 10) : 500;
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
  drm_wait_flip(f);
  if (f->saved_crtc) {
    if (f->saved_crtc->buffer_id)
      drmModeSetCrtc(f->fd, f->crtc_id, f->saved_crtc->buffer_id,
                     f->saved_crtc->x, f->saved_crtc->y, &f->conn_id, 1,
                     &f->saved_crtc->mode);
    else
      drmModeSetCrtc(f->fd, f->crtc_id, 0, 0, 0, NULL, 0, NULL);
    drmModeFreeCrtc(f->saved_crtc);
  }
  for (int i = 0; i < 2; i++) {
    if (f->fb_id[i])
      drmModeRmFB(f->fd, f->fb_id[i]);
    if (f->dumb_map[i])
      munmap(f->dumb_map[i], f->dumb_size[i]);
    if (f->dumb_handle[i]) {
      struct drm_mode_destroy_dumb d = {.handle = f->dumb_handle[i]};
      drmIoctl(f->fd, DRM_IOCTL_MODE_DESTROY_DUMB, &d);
    }
  }
  if (f->drm_master)
    drmDropMaster(f->fd);
  if (f->fb)
    munmap(f->fb, f->fb_size);
  if (f->fd >= 0)
    close(f->fd);
  ct_linux_input_destroy(f->input);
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
  if (f->input)
    f->have_mouse = ct_linux_input_pointer(f->input, &f->mx, &f->my);
  render_scene(f, be->font, scene);

  if (f->dump) {
    if (!f->dump_done && ct_now_ms() - f->dump_start >= f->dump_delay) {
      f->dump_done = true;
      if (write_bmp(f->dump_path, f->canvas, f->w, f->h))
        CT_LOG("drm dump saved: %s", f->dump_path);
      else
        CT_WARN("drm dump failed: %s", f->dump_path);
      CtInputEvent quit;
      memset(&quit, 0, sizeof quit);
      quit.type = CT_INPUT_QUIT;
      qpush(f, &quit);
    }
    return;
  }

  drm_wait_flip(f);
  int back = 1 - f->front;
  drm_copy_frame(f, back);
  if (drmModePageFlip(f->fd, f->crtc_id, f->fb_id[back],
                      DRM_MODE_PAGE_FLIP_EVENT, f) == 0) {
    f->flip_pending = true;
    f->front = back;
  } else {
    if (drmModeSetCrtc(f->fd, f->crtc_id, f->fb_id[back], 0, 0, &f->conn_id,
                       1, &f->mode) < 0)
      CT_WARN("drm: page flip and CRTC fallback failed");
    f->front = back;
  }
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

CtBackend *ct_backend_drm_new(void)
{
  CtBackend *be = calloc(1, sizeof *be);
  if (!be)
    return NULL;
  be->name = "drm";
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


int ct_drm_list_displays(FILE *out)
{
  int found = 0;
  for (int i = 0; i < 16; i++) {
    char path[64];
    snprintf(path, sizeof path, "/dev/dri/card%d", i);
    int fd = open(path, O_RDWR | O_CLOEXEC);
    if (fd < 0)
      continue;
    drmModeRes *res = drmModeGetResources(fd);
    if (!res) {
      close(fd);
      continue;
    }
    for (int j = 0; j < res->count_connectors; j++) {
      drmModeConnector *c = drmModeGetConnector(fd, res->connectors[j]);
      if (!c)
        continue;
      char name[64];
      drm_conn_name(c->connector_type, c->connector_type_id, name,
                    sizeof name);
      bool connected = c->connection == DRM_MODE_CONNECTED && c->count_modes > 0;
      fprintf(out, "%s %-10s %s\n", path, name,
              connected ? "connected" : "disconnected");
      if (connected) {
        found++;
        const drmModeModeInfo *pref = drm_preferred_mode(c);
        for (int k = 0; k < c->count_modes; k++) {
          const drmModeModeInfo *m = &c->modes[k];
          fprintf(out, "  %dx%d@%d%s%s\n", m->hdisplay, m->vdisplay,
                  m->vrefresh, m == pref ? " preferred" : "",
                  (m->type & DRM_MODE_TYPE_DRIVER) ? " driver" : "");
        }
      }
      drmModeFreeConnector(c);
    }
    drmModeFreeResources(res);
    close(fd);
  }
  if (found == 0)
    fprintf(out, "no connected DRM displays found\n");
  return found;
}
