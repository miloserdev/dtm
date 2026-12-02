#include "dtm/backend.h"

#include <SDL3/SDL.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#ifdef DTM_HAVE_KDE_BLUR
#include "ext-background-effect-v1-client-protocol.h"
#include "org-kde-kwin-blur-client-protocol.h"
#include <wayland-client.h>
#endif

#define EVQ_CAP 512
#define GTEX_CAP 8192
#define ITEX_CAP 64
#define ATLAS_SIZE 2048
#define ATLAS_GAP 1
#define BATCH_VERTS 8192

typedef struct {
    uint64_t key;
    float u0, v0, u1, v1;
    int w, h;
    bool used;
} GlyphTex;

typedef struct {
    uint64_t tag;
    SDL_Texture *tex;
} ImageTex;

typedef struct {
    SDL_Window *win;
    SDL_Renderer *ren;
    DtmInputEvent q[EVQ_CAP];
    int qhead, qtail, qcount;
    int pw, ph;
    float sx, sy;
    bool resize_pending;
    int rw, rh;
    float glow_radius;
    GlyphTex *gtex;
    int gtex_cap;
    SDL_Texture *atlas;
    int atlas_x, atlas_y, atlas_row_h;
    float white_u, white_v;
    SDL_Vertex *batch;
    int batch_n;
    ImageTex *itex;
    int itex_next;
    SDL_Cursor *cursors[DTM_CURSOR_COUNT];
    int last_cursor;
    bool initialized;
    char *shot_path;
    uint64_t shot_start;
    uint64_t shot_delay;
    bool shot_done;
    FILE *rec;
    uint8_t *rec_last;
    size_t rec_size;
    int rec_fps;
    bool rec_has;
    uint64_t rec_next_ms;
#ifdef DTM_HAVE_KDE_BLUR
    struct wl_registry *blur_registry;
    struct wl_display *blur_display;
    struct wl_surface *blur_surface;
    bool blur_wanted;
    struct wl_compositor *compositor;
    struct ext_background_effect_manager_v1 *bg_manager;
    struct ext_background_effect_surface_v1 *bg_effect;
    bool bg_blur_cap;
    struct org_kde_kwin_blur_manager *blur_manager;
    struct org_kde_kwin_blur *blur;
#endif
} Sdl;

static FILE *rec_start(int width, int height, int *fps_out);

static void update_metrics(Sdl *s)
{
    int lw = 0, lh = 0;
    SDL_GetWindowSize(s->win, &lw, &lh);
    SDL_GetWindowSizeInPixels(s->win, &s->pw, &s->ph);
    s->sx = lw > 0 ? (float)s->pw / (float)lw : 1.0f;
    s->sy = lh > 0 ? (float)s->ph / (float)lh : 1.0f;
}

static void push_event(Sdl *s, const DtmInputEvent *ev)
{
    if (s->qcount >= EVQ_CAP)
        return;
    s->q[s->qtail] = *ev;
    s->qtail = (s->qtail + 1) % EVQ_CAP;
    s->qcount++;
}

static int pop_event(Sdl *s, DtmInputEvent *out)
{
    if (s->qcount <= 0)
        return 0;
    *out = s->q[s->qhead];
    s->qhead = (s->qhead + 1) % EVQ_CAP;
    s->qcount--;
    return 1;
}

static uint8_t map_mods(SDL_Keymod m)
{
    uint8_t mods = 0;
    if (m & SDL_KMOD_SHIFT) mods |= DTM_MOD_SHIFT;
    if (m & SDL_KMOD_CTRL) mods |= DTM_MOD_CTRL;
    if (m & SDL_KMOD_ALT) mods |= DTM_MOD_ALT;
    if (m & SDL_KMOD_GUI) mods |= DTM_MOD_SUPER;
    return mods;
}

static uint32_t sdl_to_xkb(SDL_Keycode k)
{
    switch (k) {
    case SDLK_LSHIFT: return XKB_KEY_Shift_L;
    case SDLK_RSHIFT: return XKB_KEY_Shift_R;
    case SDLK_LCTRL: return XKB_KEY_Control_L;
    case SDLK_RCTRL: return XKB_KEY_Control_R;
    case SDLK_LALT: return XKB_KEY_Alt_L;
    case SDLK_RALT: return XKB_KEY_Alt_R;
    case SDLK_LGUI: return XKB_KEY_Super_L;
    case SDLK_RGUI: return XKB_KEY_Super_R;
    case SDLK_CAPSLOCK: return XKB_KEY_Caps_Lock;
    case SDLK_MODE: return XKB_KEY_ISO_Level3_Shift;
    case SDLK_RETURN:
    case SDLK_KP_ENTER: return XKB_KEY_Return;
    case SDLK_ESCAPE: return XKB_KEY_Escape;
    case SDLK_BACKSPACE: return XKB_KEY_BackSpace;
    case SDLK_TAB: return XKB_KEY_Tab;
    case SDLK_SPACE: return XKB_KEY_space;
    case SDLK_LEFT: return XKB_KEY_Left;
    case SDLK_RIGHT: return XKB_KEY_Right;
    case SDLK_UP: return XKB_KEY_Up;
    case SDLK_DOWN: return XKB_KEY_Down;
    case SDLK_HOME: return XKB_KEY_Home;
    case SDLK_END: return XKB_KEY_End;
    case SDLK_PAGEUP: return XKB_KEY_Prior;
    case SDLK_PAGEDOWN: return XKB_KEY_Next;
    case SDLK_INSERT: return XKB_KEY_Insert;
    case SDLK_DELETE: return XKB_KEY_Delete;
    case SDLK_F1: return XKB_KEY_F1;
    case SDLK_F2: return XKB_KEY_F2;
    case SDLK_F3: return XKB_KEY_F3;
    case SDLK_F4: return XKB_KEY_F4;
    case SDLK_F5: return XKB_KEY_F5;
    case SDLK_F6: return XKB_KEY_F6;
    case SDLK_F7: return XKB_KEY_F7;
    case SDLK_F8: return XKB_KEY_F8;
    case SDLK_F9: return XKB_KEY_F9;
    case SDLK_F10: return XKB_KEY_F10;
    case SDLK_F11: return XKB_KEY_F11;
    case SDLK_F12: return XKB_KEY_F12;
    default: break;
    }
    if (k >= 0x20 && k <= 0x7e)
        return (uint32_t)k;
    if (k >= 0xA0)
        return (uint32_t)k;
    return 0;
}

static int sdl_button(uint8_t b)
{
    switch (b) {
    case SDL_BUTTON_LEFT: return 1;
    case SDL_BUTTON_MIDDLE: return 2;
    case SDL_BUTTON_RIGHT: return 3;
    default: return 0;
    }
}

static void translate_event(Sdl *s, const SDL_Event *e)
{
    DtmInputEvent ev;
    memset(&ev, 0, sizeof ev);

    switch (e->type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        ev.type = DTM_INPUT_KEY;
        ev.key = sdl_to_xkb(e->key.key);
        ev.mods = map_mods(e->key.mod);
        if (e->key.mod & SDL_KMOD_MODE)
            ev.mods &= (uint8_t)~DTM_MOD_ALT;
        ev.pressed = e->key.down;
        ev.repeat = e->key.repeat;
        if (ev.key)
            push_event(s, &ev);
        break;
    case SDL_EVENT_TEXT_INPUT:
        ev.type = DTM_INPUT_TEXT;
        snprintf(ev.text, sizeof ev.text, "%s", e->text.text);
        if (ev.text[0])
            push_event(s, &ev);
        break;
    case SDL_EVENT_MOUSE_MOTION:
        ev.type = DTM_INPUT_MOUSE_MOVE;
        ev.x = (int)(e->motion.x * s->sx);
        ev.y = (int)(e->motion.y * s->sy);
        push_event(s, &ev);
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        ev.type = DTM_INPUT_MOUSE_BUTTON;
        ev.button = sdl_button(e->button.button);
        ev.pressed = e->button.down;
        ev.x = (int)(e->button.x * s->sx);
        ev.y = (int)(e->button.y * s->sy);
        ev.clicks = e->button.clicks > 0 ? e->button.clicks : 1;
        ev.mods = map_mods(SDL_GetModState());
        if (ev.button)
            push_event(s, &ev);
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        ev.type = DTM_INPUT_MOUSE_WHEEL;
        ev.wheel_x = e->wheel.x;
        ev.wheel_y = e->wheel.y;
        ev.x = (int)(e->wheel.mouse_x * s->sx);
        ev.y = (int)(e->wheel.mouse_y * s->sy);
        push_event(s, &ev);
        break;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        s->pw = (int)e->window.data1;
        s->ph = (int)e->window.data2;
        update_metrics(s);
        s->resize_pending = true;
        break;
    case SDL_EVENT_WINDOW_RESIZED:
        update_metrics(s);
        s->resize_pending = true;
        break;
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        ev.type = DTM_INPUT_QUIT;
        push_event(s, &ev);
        break;
    case SDL_EVENT_QUIT:
        ev.type = DTM_INPUT_QUIT;
        push_event(s, &ev);
        break;
    default:
        break;
    }
}

static void drain_events(Sdl *s)
{
    SDL_Event e;
    while (SDL_PollEvent(&e))
        translate_event(s, &e);
}

#ifdef DTM_HAVE_KDE_BLUR
static void apply_blur_region(Sdl *s)
{
    if (!s->bg_effect || !s->compositor)
        return;
    struct wl_region *region = wl_compositor_create_region(s->compositor);
    if (!region)
        return;
    wl_region_add(region, 0, 0, 16384, 16384);
    ext_background_effect_surface_v1_set_blur_region(s->bg_effect, region);
    wl_region_destroy(region);
}

static void bg_capabilities(void *data,
                            struct ext_background_effect_manager_v1 *manager,
                            uint32_t flags)
{
    (void)manager;
    Sdl *s = data;
    s->bg_blur_cap =
        (flags & EXT_BACKGROUND_EFFECT_MANAGER_V1_CAPABILITY_BLUR) != 0;
    if (s->bg_blur_cap && s->blur_wanted) {
        if (!s->bg_effect && s->bg_manager && s->blur_surface &&
            s->compositor) {
            s->bg_effect =
                ext_background_effect_manager_v1_get_background_effect(
                    s->bg_manager, s->blur_surface);
        }
        if (s->bg_effect) {
            apply_blur_region(s);
            DTM_LOG("KDE background blur enabled");
        }
    }
}

static void blur_registry_global(void *data, struct wl_registry *registry,
                                 uint32_t name, const char *interface,
                                 uint32_t version)
{
    Sdl *s = data;
    if (strcmp(interface, wl_compositor_interface.name) == 0) {
        if (!s->compositor) {
            uint32_t v = version < 4 ? version : 4;
            s->compositor = wl_registry_bind(registry, name,
                                             &wl_compositor_interface, v);
        }
        return;
    }
    if (strcmp(interface,
               ext_background_effect_manager_v1_interface.name) == 0) {
        if (!s->bg_manager) {
            uint32_t v = version < 1 ? version : 1;
            s->bg_manager = wl_registry_bind(
                registry, name,
                &ext_background_effect_manager_v1_interface, v);
            static const struct ext_background_effect_manager_v1_listener
                bg_listener = {.capabilities = bg_capabilities};
            ext_background_effect_manager_v1_add_listener(
                s->bg_manager, &bg_listener, s);
        }
        return;
    }
    if (strcmp(interface, org_kde_kwin_blur_manager_interface.name) == 0) {
        if (!s->blur_manager) {
            uint32_t v = version < 1 ? version : 1;
            s->blur_manager = wl_registry_bind(
                registry, name, &org_kde_kwin_blur_manager_interface, v);
        }
    }
}

static void blur_registry_global_remove(void *data, struct wl_registry *registry,
                                        uint32_t name)
{
    (void)data;
    (void)registry;
    (void)name;
}

static void sdl_kde_blur_init(Sdl *s)
{
    if (s->blur_registry)
        return;
    SDL_PropertiesID props = SDL_GetWindowProperties(s->win);
    s->blur_display = SDL_GetPointerProperty(
        props, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, NULL);
    s->blur_surface = SDL_GetPointerProperty(
        props, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, NULL);
    if (!s->blur_display || !s->blur_surface)
        return;

    s->blur_registry = wl_display_get_registry(s->blur_display);
    if (!s->blur_registry)
        return;
    static const struct wl_registry_listener listener = {
        .global = blur_registry_global,
        .global_remove = blur_registry_global_remove,
    };
    wl_registry_add_listener(s->blur_registry, &listener, s);
    wl_display_roundtrip(s->blur_display);
}

static void sdl_kde_blur_apply(Sdl *s, bool enabled)
{
    if (!s->blur_registry)
        return;
    s->blur_wanted = enabled;

    if (!enabled) {
        if (s->bg_effect) {
            ext_background_effect_surface_v1_destroy(s->bg_effect);
            s->bg_effect = NULL;
        }
        if (s->blur) {
            org_kde_kwin_blur_manager_unset(s->blur_manager, s->blur_surface);
            org_kde_kwin_blur_release(s->blur);
            s->blur = NULL;
        }
        DTM_LOG("KDE background blur disabled");
        return;
    }

    if (s->bg_manager && !s->bg_effect) {
        if (!s->compositor) {
            DTM_LOG("Wayland compositor is not available for blur region");
            return;
        }
        s->bg_effect = ext_background_effect_manager_v1_get_background_effect(
            s->bg_manager, s->blur_surface);
        if (s->bg_effect) {
            apply_blur_region(s);
            DTM_LOG("KDE background blur requested");
        }
        return;
    }
    if (s->blur_manager && !s->blur) {
        s->blur = org_kde_kwin_blur_manager_create(s->blur_manager,
                                                   s->blur_surface);
        if (s->blur) {
            org_kde_kwin_blur_set_region(s->blur, NULL);
            org_kde_kwin_blur_commit(s->blur);
            DTM_LOG("KDE blur behind requested");
        }
        return;
    }
    if (!s->bg_manager && !s->blur_manager)
        DTM_LOG("KDE background blur is not available");
}

static void sdl_set_blur(DtmBackend *be, bool enabled)
{
    Sdl *s = be->impl;
    if (!s || !s->win)
        return;
    if (strcmp(SDL_GetCurrentVideoDriver(), "wayland") != 0)
        return;
    sdl_kde_blur_init(s);
    sdl_kde_blur_apply(s, enabled);
}
#endif

static void batch_flush(Sdl *s)
{
    if (s->batch_n > 0 && s->atlas)
        SDL_RenderGeometry(s->ren, s->atlas, s->batch, s->batch_n, NULL, 0);
    s->batch_n = 0;
}

static void atlas_reset(Sdl *s)
{
    batch_flush(s);
    if (s->atlas) {
        SDL_DestroyTexture(s->atlas);
        s->atlas = NULL;
    }
    if (s->gtex) {
        for (int i = 0; i < s->gtex_cap; i++) {
            s->gtex[i].used = false;
            s->gtex[i].key = 0;
        }
    }
    s->atlas = SDL_CreateTexture(s->ren, SDL_PIXELFORMAT_RGBA32,
                                 SDL_TEXTUREACCESS_STATIC, ATLAS_SIZE,
                                 ATLAS_SIZE);
    if (!s->atlas)
        return;
    SDL_SetTextureBlendMode(s->atlas, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(s->atlas, SDL_SCALEMODE_NEAREST);
    uint32_t white[4] = {0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu};
    SDL_Rect wr = {0, 0, 2, 2};
    SDL_UpdateTexture(s->atlas, &wr, white, 2 * 4);
    s->white_u = 0.5f / (float)ATLAS_SIZE;
    s->white_v = 0.5f / (float)ATLAS_SIZE;
    s->atlas_x = 2 + ATLAS_GAP;
    s->atlas_y = 0;
    s->atlas_row_h = 2;
}

static bool atlas_alloc(Sdl *s, int w, int h, int *out_x, int *out_y)
{
    if (!s->atlas || w <= 0 || h <= 0 || w > ATLAS_SIZE || h > ATLAS_SIZE)
        return false;
    if (s->atlas_x + w > ATLAS_SIZE) {
        s->atlas_x = 0;
        s->atlas_y += s->atlas_row_h + ATLAS_GAP;
        s->atlas_row_h = 0;
    }
    if (s->atlas_y + h > ATLAS_SIZE)
        return false;
    *out_x = s->atlas_x;
    *out_y = s->atlas_y;
    s->atlas_x += w + ATLAS_GAP;
    if (h > s->atlas_row_h)
        s->atlas_row_h = h;
    return true;
}

static SDL_FColor vcolor(DtmColor c)
{
    return (SDL_FColor){c.r / 255.0f, c.g / 255.0f, c.b / 255.0f,
                        c.a / 255.0f};
}

static void push_quad(Sdl *s, float x0, float y0, float x1, float y1, float u0,
                      float v0, float u1, float v1, SDL_FColor color)
{
    if (s->batch_n + 6 > BATCH_VERTS)
        batch_flush(s);
    SDL_Vertex *v = s->batch + s->batch_n;
    SDL_FPoint p0 = {x0, y0}, p1 = {x1, y0}, p2 = {x1, y1}, p3 = {x0, y1};
    SDL_FPoint t0 = {u0, v0}, t1 = {u1, v0}, t2 = {u1, v1}, t3 = {u0, v1};
    v[0] = (SDL_Vertex){p0, color, t0};
    v[1] = (SDL_Vertex){p1, color, t1};
    v[2] = (SDL_Vertex){p2, color, t2};
    v[3] = (SDL_Vertex){p0, color, t0};
    v[4] = (SDL_Vertex){p2, color, t2};
    v[5] = (SDL_Vertex){p3, color, t3};
    s->batch_n += 6;
}

static bool sdl_init(DtmBackend *be, const DtmConfig *cfg, char *err, size_t errsz)
{
    Sdl *s = calloc(1, sizeof *s);
    if (!s) {
        snprintf(err, errsz, "out of memory");
        return false;
    }
    be->impl = s;
    s->glow_radius = cfg->glow_radius;

    const char *driver = cfg->backend;
    if (strcmp(driver, "x11") == 0 || strcmp(driver, "wayland") == 0 ||
        strcmp(driver, "kmsdrm") == 0)
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, driver);

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        snprintf(err, errsz, "SDL_Init failed: %s", SDL_GetError());
        return false;
    }
    s->initialized = true;

    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    bool kms = strcmp(cfg->backend, "kmsdrm") == 0;
    if (!cfg->decorations)
        flags |= SDL_WINDOW_BORDERLESS;
    if (!kms && cfg->bg.a < 255)
        flags |= SDL_WINDOW_TRANSPARENT;
    if (kms)
        flags |= SDL_WINDOW_FULLSCREEN;

    s->win = SDL_CreateWindow(cfg->title, cfg->width, cfg->height, flags);
    if (!s->win) {
        snprintf(err, errsz, "SDL_CreateWindow failed: %s", SDL_GetError());
        return false;
    }
    s->ren = SDL_CreateRenderer(s->win, NULL);
    if (!s->ren) {
        snprintf(err, errsz, "SDL_CreateRenderer failed: %s", SDL_GetError());
        return false;
    }
    /* The compositor already paces presentation; blocking on vsync here only
     * adds input latency when a frame misses its refresh deadline. */
    SDL_SetRenderVSync(s->ren, 0);
    SDL_SetRenderDrawBlendMode(s->ren, SDL_BLENDMODE_BLEND);

    if (cfg->opacity < 0.999f)
        SDL_SetWindowOpacity(s->win, cfg->opacity);
    SDL_StartTextInput(s->win);
#ifdef DTM_HAVE_KDE_BLUR
    sdl_set_blur(be, cfg->blur);
#endif

    s->gtex_cap = GTEX_CAP;
    s->gtex = calloc((size_t)s->gtex_cap, sizeof *s->gtex);
    s->itex = calloc(ITEX_CAP, sizeof *s->itex);
    s->batch = malloc((size_t)BATCH_VERTS * sizeof *s->batch);
    if (!s->gtex || !s->itex || !s->batch) {
        snprintf(err, errsz, "out of memory");
        return false;
    }
    atlas_reset(s);
    if (!s->atlas) {
        snprintf(err, errsz, "cannot create glyph atlas: %s", SDL_GetError());
        return false;
    }
    s->last_cursor = -1;
    s->cursors[DTM_CURSOR_DEFAULT] =
        SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_DEFAULT);
    s->cursors[DTM_CURSOR_MOVE] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_MOVE);
    s->cursors[DTM_CURSOR_EW] =
        SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_EW_RESIZE);
    s->cursors[DTM_CURSOR_NS] =
        SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_NS_RESIZE);
    s->cursors[DTM_CURSOR_HAND] =
        SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_POINTER);

    update_metrics(s);
    be->scale = s->sx;
    s->resize_pending = true;

    const char *shot = getenv("DTM_SCREENSHOT");
    if (shot && *shot) {
        s->shot_path = strdup(shot);
        s->shot_start = SDL_GetTicks();
        const char *delay = getenv("DTM_SCREENSHOT_DELAY_MS");
        s->shot_delay = delay ? (uint64_t)strtoul(delay, NULL, 10) : 400;
    }
    s->rec = rec_start(cfg->width, cfg->height, &s->rec_fps);
    s->rec_next_ms = SDL_GetTicks();

    DTM_LOG("sdl3: driver=%s renderer=%s scale=%.2f size=%dx%d",
           SDL_GetCurrentVideoDriver(), SDL_GetRendererName(s->ren),
           be->scale, s->pw, s->ph);
    return true;
}

static void rec_frame(Sdl *s)
{
    if (!s->rec || !s->ren)
        return;
    uint64_t now = SDL_GetTicks();
    int step = 1000 / (s->rec_fps > 0 ? s->rec_fps : 20);
    if (s->rec_has && now < s->rec_next_ms)
        return; /* a frame is still current; wait for the next slot */
    SDL_Surface *surf = SDL_RenderReadPixels(s->ren, NULL);
    if (!surf)
        return;
    SDL_Surface *conv = surf;
    if (surf->format != SDL_PIXELFORMAT_RGBA32) {
        conv = SDL_ConvertSurface(surf, SDL_PIXELFORMAT_RGBA32);
        SDL_DestroySurface(surf);
        if (!conv)
            return;
    }
    size_t sz = (size_t)s->pw * (size_t)s->ph * 4;
    if (!s->rec_last || s->rec_size != sz) {
        uint8_t *p = realloc(s->rec_last, sz);
        if (!p) {
            SDL_DestroySurface(conv);
            return;
        }
        s->rec_last = p;
        s->rec_size = sz;
    }
    const int w = s->pw < conv->w ? s->pw : conv->w;
    const int h = s->ph < conv->h ? s->ph : conv->h;
    const uint8_t *src = conv->pixels;
    for (int y = 0; y < h; y++)
        memcpy(s->rec_last + (size_t)y * (size_t)s->pw * 4,
               src + (size_t)y * (size_t)conv->pitch, (size_t)w * 4);
    SDL_DestroySurface(conv);
    s->rec_has = true;
    (void)step;
}

static void rec_emit(Sdl *s)
{
    if (!s->rec || !s->rec_has)
        return;
    uint64_t now = SDL_GetTicks();
    int step = 1000 / (s->rec_fps > 0 ? s->rec_fps : 20);
    /* After long stalls resync instead of dumping hundreds of duplicates. */
    if (now > s->rec_next_ms + (uint64_t)step * 10)
        s->rec_next_ms = now;
    while (now >= s->rec_next_ms) {
        fwrite(s->rec_last, 1, s->rec_size, s->rec);
        s->rec_next_ms += (uint64_t)step;
    }
}

static FILE *rec_start(int width, int height, int *fps_out)
{
    const char *path = getenv("DTM_RECORD");
    if (!path || !*path)
        return NULL;
    int fps = 20;
    const char *rf = getenv("DTM_RECORD_FPS");
    if (rf && atoi(rf) > 0)
        fps = atoi(rf);
    char cmd[1200];
    snprintf(cmd, sizeof cmd,
             "ffmpeg -y -v error -f rawvideo -pixel_format rgba "
             "-video_size %dx%d -framerate %d -i - -c:v libx264 "
             "-preset veryfast -crf 20 -pix_fmt yuv420p '%.900s'",
             width, height, fps, path);
    FILE *f = popen(cmd, "w");
    if (!f) {
        DTM_WARN("record: cannot start ffmpeg");
        return NULL;
    }
    /* CEF children exec the same binary; without CLOEXEC they inherit the
     * pipe write end and ffmpeg never sees EOF (unfinished mp4). */
    fcntl(fileno(f), F_SETFD, FD_CLOEXEC);
    DTM_LOG("record: %s (%dx%d @ %d fps)", path, width, height, fps);
    *fps_out = fps;
    return f;
}

static void sdl_shutdown(DtmBackend *be)
{
    Sdl *s = be->impl;
    if (!s)
        return;
    if (s->rec) {
        pclose(s->rec); /* finalizes the mp4 */
        s->rec = NULL;
    }
    free(s->rec_last);
    s->rec_last = NULL;
#ifdef DTM_HAVE_KDE_BLUR
    if (s->bg_effect) {
        ext_background_effect_surface_v1_destroy(s->bg_effect);
        s->bg_effect = NULL;
    }
    if (s->bg_manager) {
        ext_background_effect_manager_v1_destroy(s->bg_manager);
        s->bg_manager = NULL;
    }
    if (s->blur) {
        org_kde_kwin_blur_release(s->blur);
        s->blur = NULL;
    }
    if (s->blur_manager) {
        org_kde_kwin_blur_manager_destroy(s->blur_manager);
        s->blur_manager = NULL;
    }
    if (s->compositor) {
        wl_compositor_destroy(s->compositor);
        s->compositor = NULL;
    }
    if (s->blur_registry) {
        wl_registry_destroy(s->blur_registry);
        s->blur_registry = NULL;
    }
#endif
    if (s->atlas) {
        SDL_DestroyTexture(s->atlas);
        s->atlas = NULL;
    }
    free(s->batch);
    s->batch = NULL;
    free(s->gtex);
    if (s->itex) {
        for (int i = 0; i < ITEX_CAP; i++) {
            if (s->itex[i].tex)
                SDL_DestroyTexture(s->itex[i].tex);
        }
        free(s->itex);
    }
    for (int i = 0; i < DTM_CURSOR_COUNT; i++) {
        if (s->cursors[i])
            SDL_DestroyCursor(s->cursors[i]);
    }
    if (s->ren)
        SDL_DestroyRenderer(s->ren);
    if (s->win)
        SDL_DestroyWindow(s->win);
    if (s->initialized)
        SDL_Quit();
    free(s->shot_path);
    free(s);
    be->impl = NULL;
}

static void sdl_wait(DtmBackend *be, int timeout_ms)
{
    Sdl *s = be->impl;
    if (!s)
        return;
    rec_emit(s);
    drain_events(s);
    if (s->qcount > 0)
        return;
    SDL_Event e;
    if (SDL_WaitEventTimeout(&e, timeout_ms))
        translate_event(s, &e);
    drain_events(s);
}

static int sdl_poll_input(DtmBackend *be, DtmInputEvent *out, int max)
{
    Sdl *s = be->impl;
    if (!s)
        return 0;
    drain_events(s);
    int n = 0;
    while (n < max && pop_event(s, &out[n]))
        n++;
    return n;
}

static bool sdl_take_resize(DtmBackend *be, int *w, int *h)
{
    Sdl *s = be->impl;
    if (!s || !s->resize_pending)
        return false;
    s->resize_pending = false;
    *w = s->pw;
    *h = s->ph;
    return true;
}

static uint64_t glyph_tex_key(const DtmFont *font, uint32_t cp, bool bold,
                              bool italic)
{
    uint64_t fk = (uint64_t)(uintptr_t)font;
    return (uint64_t)cp | (bold ? 0x2000000ull : 0ull) |
           (italic ? 0x4000000ull : 0ull) | (fk << 32);
}

static GlyphTex *get_glyph_tex(Sdl *s, const DtmFont *font, const DtmGlyph *g,
                               uint32_t cp, bool bold, bool italic)
{
    uint64_t key = glyph_tex_key(font, cp, bold, italic);
    uint32_t idx = (uint32_t)((key * 2654435761ull) % (uint64_t)s->gtex_cap);
    GlyphTex *gt = &s->gtex[idx];
    if (gt->used && gt->key == key)
        return gt;
    if (!g || !g->bitmap || g->w <= 0 || g->h <= 0)
        return NULL;

    int ax = 0, ay = 0;
    if (!atlas_alloc(s, g->w, g->h, &ax, &ay)) {
        atlas_reset(s);
        if (!atlas_alloc(s, g->w, g->h, &ax, &ay))
            return NULL;
    }
    size_t npx = (size_t)g->w * (size_t)g->h;
    uint8_t *pix = malloc(npx * 4);
    if (!pix)
        return NULL;
    for (size_t i = 0; i < npx; i++) {
        pix[i * 4 + 0] = 255;
        pix[i * 4 + 1] = 255;
        pix[i * 4 + 2] = 255;
        pix[i * 4 + 3] = g->bitmap[i];
    }
    SDL_Rect dst = {ax, ay, g->w, g->h};
    SDL_UpdateTexture(s->atlas, &dst, pix, g->w * 4);
    free(pix);

    gt->used = true;
    gt->key = key;
    gt->w = g->w;
    gt->h = g->h;
    gt->u0 = ((float)ax + 0.5f) / (float)ATLAS_SIZE;
    gt->v0 = ((float)ay + 0.5f) / (float)ATLAS_SIZE;
    gt->u1 = ((float)(ax + g->w) - 0.5f) / (float)ATLAS_SIZE;
    gt->v1 = ((float)(ay + g->h) - 0.5f) / (float)ATLAS_SIZE;
    return gt;
}

static SDL_Texture *get_image_tex(Sdl *s, const DtmDrawCmd *c)
{
    if (!s->itex || !c->rgba || c->img_w <= 0 || c->img_h <= 0)
        return NULL;
    for (int i = 0; i < ITEX_CAP; i++) {
        if (s->itex[i].tex && s->itex[i].tag == c->image_tag)
            return s->itex[i].tex;
    }
    int slot = s->itex_next++ % ITEX_CAP;
    if (s->itex[slot].tex) {
        SDL_DestroyTexture(s->itex[slot].tex);
        s->itex[slot].tex = NULL;
        s->itex[slot].tag = 0;
    }
    SDL_Texture *tex = SDL_CreateTexture(s->ren, SDL_PIXELFORMAT_RGBA32,
                                         SDL_TEXTUREACCESS_STATIC, c->img_w,
                                         c->img_h);
    if (!tex)
        return NULL;
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    SDL_UpdateTexture(tex, NULL, c->rgba, c->img_w * 4);
    s->itex[slot].tex = tex;
    s->itex[slot].tag = c->image_tag;
    return tex;
}

static void sdl_present(DtmBackend *be, const DtmScene *scene)
{
    Sdl *s = be->impl;
    if (!s || !s->ren)
        return;

    SDL_SetRenderDrawBlendMode(s->ren, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(s->ren, scene->clear.r, scene->clear.g,
                           scene->clear.b, scene->clear.a);
    SDL_RenderClear(s->ren);
    SDL_SetRenderDrawBlendMode(s->ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderClipRect(s->ren, NULL);

    for (int i = 0; i < scene->len; i++) {
        const DtmDrawCmd *c = &scene->cmds[i];
        switch (c->type) {
        case DTM_DRAW_CLIP: {
            batch_flush(s);
            SDL_Rect r;
            r.x = (int)floorf(c->rect.x);
            r.y = (int)floorf(c->rect.y);
            r.w = (int)ceilf(c->rect.w);
            r.h = (int)ceilf(c->rect.h);
            SDL_SetRenderClipRect(s->ren, &r);
            break;
        }
        case DTM_DRAW_RECT:
            push_quad(s, c->rect.x, c->rect.y, c->rect.x + c->rect.w,
                      c->rect.y + c->rect.h, s->white_u, s->white_v,
                      s->white_u, s->white_v, vcolor(c->color));
            break;
        case DTM_DRAW_GLYPH: {
            const DtmFont *font = c->font ? c->font : be->font;
            const DtmFontMetrics *metrics = dtm_font_metrics(font);
            const DtmGlyph *g = dtm_font_glyph((DtmFont *)font, c->cp, c->bold,
                                             c->italic);
            GlyphTex *gt = get_glyph_tex(s, font, g, c->cp, c->bold, c->italic);
            if (!gt || !g || !metrics)
                break;
            float x = c->rect.x + (c->rect.w - (float)g->advance) * 0.5f +
                      (float)g->bearing_x;
            float y = c->rect.y + (float)metrics->baseline - (float)g->bearing_y;
            x = floorf(x + 0.5f);
            y = floorf(y + 0.5f);
            float x1 = x + (float)g->w;
            float y1 = y + (float)g->h;

            if (c->glow > 0.01f && s->glow_radius > 0.5f) {
                float rad = s->glow_radius * c->glow;
                DtmColor gc = c->color;
                gc.a = (uint8_t)(c->color.a * 0.16f * c->glow);
                SDL_FColor gcol = vcolor(gc);
                for (int k = 0; k < 8; k++) {
                    float ang = (float)k * 0.7853982f;
                    float ox = cosf(ang) * rad;
                    float oy = sinf(ang) * rad;
                    push_quad(s, x + ox, y + oy, x1 + ox, y1 + oy, gt->u0,
                              gt->v0, gt->u1, gt->v1, gcol);
                }
            }
            push_quad(s, x, y, x1, y1, gt->u0, gt->v0, gt->u1, gt->v1,
                      vcolor(c->color));
            break;
        }
        case DTM_DRAW_IMAGE: {
            batch_flush(s);
            SDL_Texture *tex = get_image_tex(s, c);
            if (tex) {
                SDL_FRect dst = {c->rect.x, c->rect.y, c->rect.w, c->rect.h};
                SDL_RenderTexture(s->ren, tex, NULL, &dst);
            }
            break;
        }
        }
    }

    batch_flush(s);
    SDL_SetRenderClipRect(s->ren, NULL);

    rec_frame(s);

    if (s->shot_path && !s->shot_done &&
        SDL_GetTicks() - s->shot_start >= s->shot_delay) {
        s->shot_done = true;
        SDL_Surface *surf = SDL_RenderReadPixels(s->ren, NULL);
        if (surf) {
            if (SDL_SaveBMP(surf, s->shot_path))
                DTM_LOG("screenshot saved: %s", s->shot_path);
            else
                DTM_WARN("screenshot failed: %s", SDL_GetError());
            SDL_DestroySurface(surf);
        } else {
            DTM_WARN("SDL_RenderReadPixels failed: %s", SDL_GetError());
        }
        DtmInputEvent quit = {.type = DTM_INPUT_QUIT};
        push_event(s, &quit);
    }

    SDL_RenderPresent(s->ren);
}

static void sdl_set_title(DtmBackend *be, const char *title)
{
    Sdl *s = be->impl;
    if (s && s->win)
        SDL_SetWindowTitle(s->win, title);
}

static void sdl_set_opacity(DtmBackend *be, float opacity)
{
    Sdl *s = be->impl;
    if (s && s->win)
        SDL_SetWindowOpacity(s->win, opacity);
}

static void sdl_bell(DtmBackend *be)
{
    Sdl *s = be->impl;
    if (s && s->win)
        SDL_FlashWindow(s->win, SDL_FLASH_BRIEFLY);
}

static bool sdl_clipboard_get(DtmBackend *be, char *buf, size_t cap)
{
    (void)be;
    char *text = SDL_GetClipboardText();
    if (!text)
        return false;
    snprintf(buf, cap, "%s", text);
    SDL_free(text);
    return true;
}

static bool sdl_clipboard_set(DtmBackend *be, const char *text)
{
    (void)be;
    return SDL_SetClipboardText(text);
}

static void sdl_set_cursor(DtmBackend *be, DtmCursorKind kind)
{
    Sdl *s = be->impl;
    if (!s || kind < 0 || kind >= DTM_CURSOR_COUNT)
        return;
    if ((int)kind == s->last_cursor)
        return;
    if (s->cursors[kind])
        SDL_SetCursor(s->cursors[kind]);
    s->last_cursor = (int)kind;
}

static void sdl_capture_mouse(DtmBackend *be, bool enabled)
{
    (void)be;
    SDL_CaptureMouse(enabled);
}

static void sdl_font_changed(DtmBackend *be)
{
    Sdl *s = be->impl;
    if (s)
        atlas_reset(s);
}

DtmBackend *dtm_backend_sdl_new(void)
{
    DtmBackend *be = calloc(1, sizeof *be);
    if (!be)
        return NULL;
    be->name = "sdl3";
    be->present_interval = 1.0f / 12.0f;
    be->min_interval = 0.0f;
    be->own_input = false;
    be->init = sdl_init;
    be->shutdown = sdl_shutdown;
    be->wait = sdl_wait;
    be->poll_input = sdl_poll_input;
    be->take_resize = sdl_take_resize;
    be->present = sdl_present;
    be->set_title = sdl_set_title;
    be->set_opacity = sdl_set_opacity;
    be->bell = sdl_bell;
    be->clipboard_get = sdl_clipboard_get;
    be->clipboard_set = sdl_clipboard_set;
    be->set_cursor = sdl_set_cursor;
    be->capture_mouse = sdl_capture_mouse;
    be->font_changed = sdl_font_changed;
#ifdef DTM_HAVE_KDE_BLUR
    be->set_blur = sdl_set_blur;
#endif
    return be;
}
