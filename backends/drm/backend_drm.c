#include "dtm/backend.h"
#include "soft_render.h"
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
    DtmLinuxInput *input;
    drmEventContext drm_ev;

    DtmInputEvent q[FB_EVQ_CAP];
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

static void qpush(Fb *f, const DtmInputEvent *ev)
{
    if (f->qc >= FB_EVQ_CAP)
        return;
    f->q[f->qt] = *ev;
    f->qt = (f->qt + 1) % FB_EVQ_CAP;
    f->qc++;
}

static int qpop(Fb *f, DtmInputEvent *out)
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

static bool drm_find_target(const DtmConfig *cfg, char *card, size_t card_cap,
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
  /* Flip events are normally consumed by the combined poll in fb_wait();
   * this is only a bounded fallback for presentations outside that cadence. */
  for (int i = 0; i < 4 && f->flip_pending; i++) {
    struct pollfd p = {.fd = f->fd, .events = POLLIN, .revents = 0};
    int r = poll(&p, 1, 2);
    if (r < 0 && errno == EINTR)
      continue;
    if (r <= 0)
      break;
    drmHandleEvent(f->fd, &f->drm_ev);
  }
  f->flip_pending = false;
}

static void drm_copy_frame(Fb *f, int idx)
{
  for (int y = 0; y < f->h; y++)
    memcpy(f->dumb_map[idx] + (size_t)y * f->dumb_pitch[idx],
           f->canvas + (size_t)y * f->w, (size_t)f->w * sizeof(uint32_t));
}

static bool fb_init(DtmBackend *be, const DtmConfig *cfg, char *err, size_t errsz)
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
  DTM_LOG("drm: %s %s %dx%d@%d", card, cname, mode.hdisplay, mode.vdisplay,
         mode.vrefresh);
  drmModeFreeConnector(conn);
  drmModeFreeResources(res);

  f->console_handle = dtm_linux_console_graphics_enter();
  f->input = dtm_linux_input_create(f->w, f->h, err, errsz);
  if (!f->input)
    return false;
  f->drm_ev.version = DRM_EVENT_CONTEXT_VERSION;
  f->drm_ev.page_flip_handler = drm_page_flip_done;

  const char *dump = getenv("DTM_DRM_DUMP");
  if (dump && *dump) {
    f->dump = true;
    f->dump_path = strdup(dump);
    f->dump_start = dtm_now_ms();
    const char *delay = getenv("DTM_DRM_DUMP_DELAY_MS");
    f->dump_delay = delay ? strtoull(delay, NULL, 10) : 500;
  }
  f->mx = f->w / 2;
  f->my = f->h / 2;
  f->resize_pending = true;
  f->initialized = true;
  return true;
}


static void fb_shutdown(DtmBackend *be)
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
  dtm_linux_input_destroy(f->input);
  /* Hand the VT back to the kernel console, otherwise the last frame stays
   * frozen on screen in KD_GRAPHICS after exit and looks like a hang. */
  dtm_linux_console_graphics_leave(f->console_handle);
  free(f->canvas);
  free(f->dump_path);
  free(f);
  be->impl = NULL;
}


static void fb_wait(DtmBackend *be, int timeout_ms)
{
    Fb *f = be->impl;
    if (!f)
        return;
    if (!f->input) {
        poll(NULL, 0, timeout_ms);
        return;
    }
    dtm_linux_input_tick(f->input);
    /* One poll for every event source: keyboard/mouse, DRM page flips and
     * whatever arrives meanwhile must not wait on each other. */
    struct pollfd pfd[2];
    int n = 0, li_idx = -1, drm_idx = -1;
    int li_fd = dtm_linux_input_fd(f->input);
    if (li_fd >= 0) {
        li_idx = n;
        pfd[n].fd = li_fd;
        pfd[n].events = POLLIN;
        pfd[n].revents = 0;
        n++;
    }
    if (f->fd >= 0) {
        drm_idx = n;
        pfd[n].fd = f->fd;
        pfd[n].events = POLLIN;
        pfd[n].revents = 0;
        n++;
    }
    int wait_ms = dtm_linux_input_timeout(f->input, timeout_ms);
    int r = poll(pfd, (nfds_t)n, wait_ms);
    if (r > 0) {
        if (li_idx >= 0 && (pfd[li_idx].revents & POLLIN))
            dtm_linux_input_dispatch(f->input);
        if (drm_idx >= 0 && (pfd[drm_idx].revents & POLLIN))
            drmHandleEvent(f->fd, &f->drm_ev);
    }
    dtm_linux_input_tick(f->input);
    f->have_mouse = dtm_linux_input_pointer(f->input, &f->mx, &f->my);
}




static int fb_poll_input(DtmBackend *be, DtmInputEvent *out, int max)
{
    Fb *f = be->impl;
    if (!f)
        return 0;
    int n = 0;
    if (f->input)
        n = dtm_linux_input_poll(f->input, out, max);
    while (n < max && qpop(f, &out[n]))
        n++;
    return n;
}

static bool fb_take_resize(DtmBackend *be, int *w, int *h)
{
    Fb *f = be->impl;
    if (!f || !f->resize_pending)
        return false;
    f->resize_pending = false;
    *w = f->w;
    *h = f->h;
    return true;
}

static void fb_present(DtmBackend *be, const DtmScene *scene)
{
  Fb *f = be->impl;
  if (!f || !f->canvas)
    return;
  if (f->input)
    f->have_mouse = dtm_linux_input_pointer(f->input, &f->mx, &f->my);
  DtmSoftRenderer sr = {.canvas = f->canvas, .w = f->w, .h = f->h,
                        .have_mouse = f->have_mouse, .mx = f->mx,
                        .my = f->my};
  dtm_soft_render(&sr, be->font, scene);

  if (f->dump) {
    if (!f->dump_done && dtm_now_ms() - f->dump_start >= f->dump_delay) {
      f->dump_done = true;
      if (write_bmp(f->dump_path, f->canvas, f->w, f->h))
        DTM_LOG("drm dump saved: %s", f->dump_path);
      else
        DTM_WARN("drm dump failed: %s", f->dump_path);
      DtmInputEvent quit;
      memset(&quit, 0, sizeof quit);
      quit.type = DTM_INPUT_QUIT;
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
      DTM_WARN("drm: page flip and CRTC fallback failed");
    f->front = back;
  }
}


static void fb_set_title(DtmBackend *be, const char *title)
{
    (void)be;
    (void)title;
}

static void fb_set_opacity(DtmBackend *be, float opacity)
{
    (void)be;
    (void)opacity;
}

static void fb_bell(DtmBackend *be)
{
    (void)be;
    fputc('\a', stderr);
}

static bool fb_clipboard_get(DtmBackend *be, char *buf, size_t cap)
{
    (void)be;
    (void)buf;
    (void)cap;
    return false;
}

static bool fb_clipboard_set(DtmBackend *be, const char *text)
{
    (void)be;
    (void)text;
    return false;
}

static void fb_set_cursor(DtmBackend *be, DtmCursorKind kind)
{
    (void)be;
    (void)kind;
}

static void fb_capture_mouse(DtmBackend *be, bool enabled)
{
    (void)be;
    (void)enabled;
}

static void fb_font_changed(DtmBackend *be)
{
    (void)be;
}

DtmBackend *dtm_backend_drm_new(void)
{
  DtmBackend *be = calloc(1, sizeof *be);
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


int dtm_drm_list_displays(FILE *out)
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
