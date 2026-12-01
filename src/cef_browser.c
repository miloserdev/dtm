#include "cterm/cef_browser.h"
#include "cterm/keymap.h"
#include "cterm/input.h"
#include "cterm/pane.h"

#ifdef CTERM_HAVE_CEF

#include "include/cef_api_versions.h"
#define CEF_API_VERSION CEF_API_VERSION_LAST

#include "include/capi/cef_app_capi.h"
#include "include/capi/cef_browser_capi.h"
#include "include/capi/cef_client_capi.h"
#include "include/capi/cef_display_handler_capi.h"
#include "include/capi/cef_frame_capi.h"
#include "include/capi/cef_life_span_handler_capi.h"
#include "include/capi/cef_load_handler_capi.h"
#include "include/capi/cef_render_handler_capi.h"
#include "include/internal/cef_string.h"
#include "include/internal/cef_string_types.h"
#include "include/internal/cef_types.h"
#include "include/internal/cef_types_geometry.h"
#include "include/internal/cef_types_input.h"
#include "include/internal/cef_types_linux.h"

#include <dlfcn.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int (*fn_cef_execute_process)(const cef_main_args_t *, cef_app_t *,
                                      void *);
typedef int (*fn_cef_initialize)(const cef_main_args_t *, const cef_settings_t *,
                                 cef_app_t *, void *);
typedef void (*fn_cef_shutdown)(void);
typedef void (*fn_cef_do_message_loop_work)(void);
typedef int (*fn_cef_string_utf8_set)(const char *, size_t, cef_string_t *,
                                      int);
typedef int (*fn_utf16_to_utf8)(const char16_t *, size_t, cef_string_utf8_t *);
typedef void (*fn_userfree_free)(char *);
typedef cef_browser_t *(*fn_create_browser_sync)(
    const cef_window_info_t *, cef_client_t *, const cef_string_t *,
    const cef_browser_settings_t *, cef_dictionary_value_t *,
    cef_request_context_t *);

static void *cef_lib;
static fn_cef_execute_process p_execute_process;
static fn_cef_initialize p_initialize;
static fn_cef_shutdown p_shutdown;
static fn_cef_do_message_loop_work p_do_work;
static fn_cef_string_utf8_set p_str_set;
static fn_create_browser_sync p_create_sync;
static fn_utf16_to_utf8 p_utf16_to_utf8;
static fn_userfree_free p_userfree_free;
static bool cef_ok;
static char cef_lib_path[512];
static char cef_res_path[512];

struct CtCefBrowser {
    CtBrowserCallbacks cb;
    void *user;
    cef_browser_t *browser;
    cef_client_t *client;      /* owned; freed from on_before_close */
    cef_render_handler_t *rh;
    cef_display_handler_t *dh;
    cef_life_span_handler_t *lh;
    cef_load_handler_t *loh;
    int w, h;
    bool closing;
    bool created;
};

/* ------------------------------------------------------------- dlopen glue */

static bool cef_resolve_paths(char *err, size_t errsz)
{
    const char *root = getenv("CTERM_CEF_ROOT");
    const char *lib = getenv("CTERM_CEF_LIBRARY");
    const char *res = getenv("CTERM_CEF_RESOURCES");
    if (lib && *lib)
        snprintf(cef_lib_path, sizeof cef_lib_path, "%s", lib);
    else if (root && *root)
        snprintf(cef_lib_path, sizeof cef_lib_path, "%s/Release/libcef.so",
                 root);
    else
        snprintf(cef_lib_path, sizeof cef_lib_path, "./cef/libcef.so");
    if (res && *res)
        snprintf(cef_res_path, sizeof cef_res_path, "%s", res);
    else if (root && *root)
        snprintf(cef_res_path, sizeof cef_res_path, "%s/Resources", root);
    else
        snprintf(cef_res_path, sizeof cef_res_path, "./cef/Resources");

    cef_lib = dlopen(cef_lib_path, RTLD_NOW | RTLD_GLOBAL);
    if (!cef_lib) {
        snprintf(err, errsz,
                 "cannot load %s: %s (set CTERM_CEF_LIBRARY and "
                 "CTERM_CEF_RESOURCES or CTERM_CEF_ROOT)",
                 cef_lib_path, dlerror());
        return false;
    }
    p_execute_process =
        (fn_cef_execute_process)dlsym(cef_lib, "cef_execute_process");
    p_initialize = (fn_cef_initialize)dlsym(cef_lib, "cef_initialize");
    p_shutdown = (fn_cef_shutdown)dlsym(cef_lib, "cef_shutdown");
    p_do_work =
        (fn_cef_do_message_loop_work)dlsym(cef_lib, "cef_do_message_loop_work");
    p_str_set =
        (fn_cef_string_utf8_set)dlsym(cef_lib, "cef_string_utf8_set");
    p_create_sync = (fn_create_browser_sync)dlsym(
        cef_lib, "cef_browser_host_create_browser_sync");
    p_utf16_to_utf8 =
        (fn_utf16_to_utf8)dlsym(cef_lib, "cef_string_utf16_to_utf8");
    p_userfree_free =
        (fn_userfree_free)dlsym(cef_lib, "cef_string_userfree_utf8_free");
    if (!p_execute_process || !p_initialize || !p_shutdown || !p_do_work ||
        !p_str_set || !p_create_sync || !p_utf16_to_utf8 ||
        !p_userfree_free) {
        snprintf(err, errsz, "%s is missing CEF exports", cef_lib_path);
        dlclose(cef_lib);
        cef_lib = NULL;
        return false;
    }
    return true;
}

/* ------------------------------------------------------------------ app */

/* This CEF build was compiled with the full internal base layout (10 slots,
 * 80 bytes) while the shipped capi headers document 5 slots. Allocate every
 * struct with the extended base at offset 0 and the capi struct mirrored at
 * offset 40, so the callback members land where the library expects them. */
typedef struct {
    size_t size;
    void(CEF_CALLBACK *add_ref)(void *);
    int(CEF_CALLBACK *release)(void *);
    int(CEF_CALLBACK *has_one_ref)(void *);
    int(CEF_CALLBACK *has_at_least_one_ref)(void *);
    void(CEF_CALLBACK *x1)(void *);
    void(CEF_CALLBACK *x2)(void *);
    void(CEF_CALLBACK *x3)(void *);
    void(CEF_CALLBACK *x4)(void *);
    void(CEF_CALLBACK *x5)(void *);
} cef_base_x_t;

static void CEF_CALLBACK base_add_ref(cef_base_ref_counted_t *self)
{
    (void)self;
}

static int CEF_CALLBACK base_release(cef_base_ref_counted_t *self)
{
    (void)self;
    return 1;
}

static int CEF_CALLBACK base_has_one_ref(cef_base_ref_counted_t *self)
{
    (void)self;
    return 1;
}

static int CEF_CALLBACK base_has_at_least_one_ref(cef_base_ref_counted_t *self)
{
    (void)self;
    return 1;
}

static void *alloc_struct(size_t capi_size)
{
    void *p = calloc(1, capi_size + 40);
    if (!p)
        return NULL;
    cef_base_x_t *bx = p;
    bx->size = sizeof *bx;
    bx->add_ref = (void *)base_add_ref;
    bx->release = (void *)base_release;
    bx->has_one_ref = (void *)base_has_one_ref;
    bx->has_at_least_one_ref = (void *)base_has_at_least_one_ref;
    bx->x1 = (void *)base_add_ref;
    bx->x2 = (void *)base_add_ref;
    bx->x3 = (void *)base_add_ref;
    bx->x4 = (void *)base_add_ref;
    bx->x5 = (void *)base_add_ref;
    return p;
}

int ct_cef_subprocess(int argc, char **argv)
{
    char err[256];
    if (!cef_resolve_paths(err, sizeof err))
        return -1;
    cef_main_args_t args = {argc, argv};
    cef_app_t *app = alloc_struct(sizeof *app);
    int rc = p_execute_process(&args, app, NULL);
    free(app);
    dlclose(cef_lib);
    cef_lib = NULL;
    return rc;
}

bool ct_cef_init(char *err, size_t errsz)
{
    if (cef_ok)
        return true;
    if (!cef_lib && !cef_resolve_paths(err, errsz))
        return false;

    cef_main_args_t args = {0, NULL};
    cef_app_t *app = alloc_struct(sizeof *app);

    cef_settings_t settings;
    memset(&settings, 0, sizeof settings);
    settings.size = sizeof settings;
    settings.no_sandbox = getenv("CTERM_CEF_SANDBOX") ? 0 : 1;
    settings.windowless_rendering_enabled = 1;
    settings.external_message_pump = 1;
    settings.multi_threaded_message_loop = 0;
    settings.log_severity = LOGSEVERITY_WARNING;
    settings.background_color = 0xffffffff;
    p_str_set(cef_res_path, strlen(cef_res_path), &settings.resources_dir_path,
              1);
    char locales[600];
    snprintf(locales, sizeof locales, "%s/locales", cef_res_path);
    p_str_set(locales, strlen(locales), &settings.locales_dir_path, 1);

    typedef int (*fn_api_version)(void);
    fn_api_version pav = (fn_api_version)dlsym(cef_lib, "cef_api_version");
    CT_LOG("cef: lib api version %d (padded structs)", pav ? pav() : -999);

    int rc = p_initialize(&args, &settings, app, NULL);
    if (rc < 0) {
        snprintf(err, errsz, "cef_initialize failed (rc %d); see CEF log", rc);
        return false;
    }
    free(app);
    cef_ok = true;
    CT_LOG("cef: initialized (lib=%s resources=%s)", cef_lib_path,
           cef_res_path);
    return true;
}

void ct_cef_shutdown(void)
{
    if (!cef_ok)
        return;
    p_shutdown();
    cef_ok = false;
}

void ct_cef_pump(void)
{
    if (cef_ok)
        p_do_work();
}

/* --------------------------------------------------------------- handlers */

static void str16_to_utf8(const cef_string_t *src, char *out, size_t outsz)
{
    if (!src || !src->str || !out || outsz == 0)
        return;
    cef_string_utf8_t u8;
    memset(&u8, 0, sizeof u8);
    if (p_utf16_to_utf8(src->str, src->length, &u8) && u8.str) {
        snprintf(out, outsz, "%s", u8.str);
        p_userfree_free(u8.str);
    }
}

static int rh_get_screen_point(struct _cef_render_handler_t *self,
                               struct _cef_browser_t *browser, int viewX,
                               int viewY, int *screenX, int *screenY)
{
    (void)self;
    (void)browser;
    *screenX = viewX;
    *screenY = viewY;
    return 1;
}

static int rh_get_screen_info(struct _cef_render_handler_t *self,
                              struct _cef_browser_t *browser,
                              cef_screen_info_t *info)
{
    (void)self;
    (void)browser;
    (void)info;
    return 0;
}

static void rh_on_popup_show(struct _cef_render_handler_t *self,
                             struct _cef_browser_t *browser, int show)
{
    (void)self;
    (void)browser;
    (void)show;
}

static void rh_on_popup_size(struct _cef_render_handler_t *self,
                             struct _cef_browser_t *browser,
                             const cef_rect_t *rect)
{
    (void)self;
    (void)browser;
    (void)rect;
}

#define WRAP_OF_CLIENT(c) \
    ((CtCefBrowser *)((char *)(c)-offsetof(CtCefBrowser, client)))
#define WRAP_OF_RH(r) ((CtCefBrowser *)((char *)(r)-offsetof(CtCefBrowser, rh)))
#define WRAP_OF_DH(d) ((CtCefBrowser *)((char *)(d)-offsetof(CtCefBrowser, dh)))
#define WRAP_OF_LH(l) ((CtCefBrowser *)((char *)(l)-offsetof(CtCefBrowser, lh)))
#define WRAP_OF_LOH(o) ((CtCefBrowser *)((char *)(o)-offsetof(CtCefBrowser, loh)))

static void rh_get_view_rect2(struct _cef_render_handler_t *self,
                              struct _cef_browser_t *browser,
                              cef_rect_t *rect)
{
    (void)browser;
    CtCefBrowser *b = WRAP_OF_RH(self);
    rect->x = 0;
    rect->y = 0;
    rect->width = b->w > 0 ? b->w : 800;
    rect->height = b->h > 0 ? b->h : 600;
}

static void rh_on_paint2(struct _cef_render_handler_t *self,
                         struct _cef_browser_t *browser,
                         cef_paint_element_type_t type, size_t dirtyRectsCount,
                         const cef_rect_t *dirtyRects, const void *buffer,
                         int width, int height)
{
    (void)self;
    (void)browser;
    (void)dirtyRectsCount;
    (void)dirtyRects;
    if (type != PET_VIEW || !buffer || width <= 0 || height <= 0)
        return;
    CtCefBrowser *b = WRAP_OF_RH(self);
    if (b->closing || !b->cb.on_frame)
        return;
    const uint8_t *bgra = buffer;
    uint8_t *rgba = malloc((size_t)width * (size_t)height * 4);
    if (!rgba)
        return;
    size_t n = (size_t)width * (size_t)height;
    for (size_t i = 0; i < n; i++) {
        rgba[i * 4 + 0] = bgra[i * 4 + 2];
        rgba[i * 4 + 1] = bgra[i * 4 + 1];
        rgba[i * 4 + 2] = bgra[i * 4 + 0];
        rgba[i * 4 + 3] = bgra[i * 4 + 3];
    }
    b->cb.on_frame(b->user, rgba, width, height);
    free(rgba);
}

static void dh_on_address_change(struct _cef_display_handler_t *self,
                                 struct _cef_browser_t *browser,
                                 struct _cef_frame_t *frame,
                                 const cef_string_t *url)
{
    (void)browser;
    CtCefBrowser *b = WRAP_OF_DH(self);
    if (!frame || frame->is_main(frame) != 1)
        return;
    char buf[1024] = {0};
    str16_to_utf8(url, buf, sizeof buf);
    if (b->cb.on_address && buf[0])
        b->cb.on_address(b->user, buf);
}

static void dh_on_title_change(struct _cef_display_handler_t *self,
                               struct _cef_browser_t *browser,
                               const cef_string_t *title)
{
    (void)browser;
    CtCefBrowser *b = WRAP_OF_DH(self);
    char buf[1024] = {0};
    str16_to_utf8(title, buf, sizeof buf);
    if (b->cb.on_title && buf[0])
        b->cb.on_title(b->user, buf);
}

static void lh_on_before_close(struct _cef_life_span_handler_t *self,
                               struct _cef_browser_t *browser)
{
    (void)browser;
    CtCefBrowser *b = WRAP_OF_LH(self);
    free(b->rh);
    free(b->dh);
    free(b->loh);
    free(b->client);
    b->rh = NULL;
    b->dh = NULL;
    b->loh = NULL;
    b->client = NULL;
    b->browser = NULL;
}

static void loh_on_load_error(struct _cef_load_handler_t *self,
                              struct _cef_browser_t *browser,
                              struct _cef_frame_t *frame,
                              cef_errorcode_t errorCode,
                              const cef_string_t *errorText,
                              const cef_string_t *failedUrl)
{
    (void)browser;
    (void)frame;
    (void)errorCode;
    (void)failedUrl;
    CtCefBrowser *b = WRAP_OF_LOH(self);
    char buf[1024] = {0};
    str16_to_utf8(errorText, buf, sizeof buf);
    if (b->cb.on_status && buf[0])
        b->cb.on_status(b->user, buf);
}

static cef_render_handler_t *get_render_handler(struct _cef_client_t *self)
{
    return WRAP_OF_CLIENT(self)->rh;
}

static cef_display_handler_t *get_display_handler(struct _cef_client_t *self)
{
    return WRAP_OF_CLIENT(self)->dh;
}

static cef_life_span_handler_t *
get_life_span_handler(struct _cef_client_t *self)
{
    return WRAP_OF_CLIENT(self)->lh;
}

static cef_load_handler_t *get_load_handler(struct _cef_client_t *self)
{
    return WRAP_OF_CLIENT(self)->loh;
}

/* ---------------------------------------------------------------- browser */

static void str_to_cef(const char *s, cef_string_t *out)
{
    memset(out, 0, sizeof *out);
    if (s)
        p_str_set(s, strlen(s), out, 1);
}

CtCefBrowser *ct_cef_spawn(const char *url, const CtBrowserCallbacks *cb,
                           void *user, char *err, size_t errsz)
{
    if (!cef_ok && !ct_cef_init(err, errsz))
        return NULL;

    CtCefBrowser *b = calloc(1, sizeof *b);
    if (!b) {
        snprintf(err, errsz, "out of memory");
        return NULL;
    }
    b->cb = *cb;
    b->user = user;
    b->w = 800;
    b->h = 600;

    b->client = alloc_struct(sizeof(cef_client_t));
    b->rh = alloc_struct(sizeof(cef_render_handler_t));
    b->dh = alloc_struct(sizeof(cef_display_handler_t));
    b->lh = alloc_struct(sizeof(cef_life_span_handler_t));
    b->loh = alloc_struct(sizeof(cef_load_handler_t));
    if (!b->client || !b->rh || !b->dh || !b->lh || !b->loh) {
        free(b->client);
        free(b->rh);
        free(b->dh);
        free(b->lh);
        free(b->loh);
        free(b);
        snprintf(err, errsz, "out of memory");
        return NULL;
    }
    cef_client_t *cm = (cef_client_t *)((char *)b->client + 40);
    cm->get_render_handler = get_render_handler;
    cm->get_display_handler = get_display_handler;
    cm->get_life_span_handler = get_life_span_handler;
    cm->get_load_handler = get_load_handler;

    cef_render_handler_t *rm = (cef_render_handler_t *)((char *)b->rh + 40);
    rm->get_view_rect = rh_get_view_rect2;
    rm->get_screen_point = rh_get_screen_point;
    rm->get_screen_info = rh_get_screen_info;
    rm->on_popup_show = rh_on_popup_show;
    rm->on_popup_size = rh_on_popup_size;
    rm->on_paint = rh_on_paint2;

    cef_display_handler_t *dm = (cef_display_handler_t *)((char *)b->dh + 40);
    dm->on_address_change = dh_on_address_change;
    dm->on_title_change = dh_on_title_change;

    cef_life_span_handler_t *lm = (cef_life_span_handler_t *)((char *)b->lh + 40);
    lm->on_before_close = lh_on_before_close;

    cef_load_handler_t *om = (cef_load_handler_t *)((char *)b->loh + 40);
    om->on_load_error = loh_on_load_error;

    cef_window_info_t winfo;
    memset(&winfo, 0, sizeof winfo);
    winfo.size = sizeof winfo;
    winfo.windowless_rendering_enabled = 1;
    winfo.bounds.width = b->w;
    winfo.bounds.height = b->h;

    cef_browser_settings_t bset;
    memset(&bset, 0, sizeof bset);
    bset.size = sizeof bset;
    bset.background_color = 0xffffffff;

    cef_string_t url_s;
    str_to_cef(url && *url ? url : "about:blank", &url_s);

    b->browser = p_create_sync(&winfo, b->client, &url_s, &bset, NULL, NULL);
    if (!b->browser) {
        snprintf(err, errsz, "cef_create_browser_sync failed");
        ct_cef_destroy(b);
        return NULL;
    }
    b->created = true;
    if (b->cb.on_title)
        b->cb.on_title(b->user, url && *url ? url : "about:blank");
    return b;
}

void ct_cef_destroy(CtCefBrowser *b)
{
    if (!b)
        return;
    b->closing = true;
    memset(&b->cb, 0, sizeof b->cb);
    if (b->browser) {
        cef_browser_host_t *host = b->browser->get_host(b->browser);
        if (host)
            host->close_browser(host, 1);
        b->browser = NULL;
    }
    /* client/handlers are freed from on_before_close after close_browser;
     * if the browser was never created there is no callback, free directly */
    if (!b->created && b->client) {
        free(b->rh);
        free(b->dh);
        free(b->lh);
        free(b->loh);
        free(b->client);
    }
    free(b);
}

void ct_cef_resize(CtCefBrowser *b, int w, int h)
{
    if (!b || w <= 0 || h <= 0)
        return;
    b->w = w;
    b->h = h;
    if (b->browser) {
        cef_browser_host_t *host = b->browser->get_host(b->browser);
        if (host)
            host->was_resized(host);
    }
}

void ct_cef_navigate(CtCefBrowser *b, const char *url)
{
    if (!b || !b->browser || !url || !*url)
        return;
    cef_string_t s;
    str_to_cef(url, &s);
    b->browser->get_main_frame(b->browser)->load_url(
        b->browser->get_main_frame(b->browser), &s);
}

void ct_cef_command(CtCefBrowser *b, const char *cmd)
{
    if (!b || !b->browser || !cmd)
        return;
    if (!strcmp(cmd, "back"))
        b->browser->go_back(b->browser);
    else if (!strcmp(cmd, "forward"))
        b->browser->go_forward(b->browser);
    else if (!strcmp(cmd, "reload"))
        b->browser->reload(b->browser);
}

static uint32_t cef_mods(uint8_t mods)
{
    uint32_t m = 0;
    if (mods & CT_MOD_SHIFT) m |= EVENTFLAG_SHIFT_DOWN;
    if (mods & CT_MOD_CTRL) m |= EVENTFLAG_CONTROL_DOWN;
    if (mods & CT_MOD_ALT) m |= EVENTFLAG_ALT_DOWN;
    if (mods & CT_MOD_SUPER) m |= EVENTFLAG_COMMAND_DOWN;
    return m;
}

bool ct_cef_key(CtCefBrowser *b, uint32_t keysym, uint8_t mods, bool pressed,
                bool repeat)
{
    if (!b || !b->browser || keysym == 0)
        return false;
    bool plain = ((keysym >= 0x20 && keysym <= 0x7e) ||
                  (keysym >= 0xa0 && keysym <= 0x10ffff)) &&
                 !(mods & (CT_MOD_CTRL | CT_MOD_ALT | CT_MOD_SUPER));
    if (plain)
        return false; /* text arrives via ct_cef_text */

    char key[16], code[32];
    int vk = 0;
    ct_keymap_lookup(keysym, key, sizeof key, code, sizeof code, &vk);
    (void)code;
    if (vk == 0)
        return false;

    cef_key_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.size = sizeof ev;
    ev.type = pressed ? KEYEVENT_RAWKEYDOWN : KEYEVENT_KEYUP;
    ev.modifiers = cef_mods(mods);
    ev.windows_key_code = vk;
    if (keysym >= 0x20 && keysym <= 0x7e)
        ev.character = (char16_t)keysym;
    cef_browser_host_t *host = b->browser->get_host(b->browser);
    if (host)
        host->send_key_event(host, &ev);
    return true;
}

static void send_char(CtCefBrowser *b, uint32_t cp, uint8_t mods)
{
    if (!b || !b->browser)
        return;
    cef_key_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.size = sizeof ev;
    ev.type = KEYEVENT_CHAR;
    ev.modifiers = cef_mods(mods);
    ev.character = (char16_t)cp;
    ev.unmodified_character = (char16_t)cp;
    cef_browser_host_t *host = b->browser->get_host(b->browser);
    if (host)
        host->send_key_event(host, &ev);
}

void ct_cef_text(CtCefBrowser *b, const char *utf8)
{
    if (!b || !utf8)
        return;
    int off = 0;
    int len = (int)strlen(utf8);
    while (off < len) {
        uint32_t cp = 0;
        int adv = ct_utf8_decode(utf8 + off, len - off, &cp);
        if (adv <= 0)
            break;
        off += adv;
        send_char(b, cp, 0);
    }
}

void ct_cef_paste(CtCefBrowser *b, const char *utf8)
{
    ct_cef_text(b, utf8);
}

void ct_cef_mouse(CtCefBrowser *b, int action, int button, int x, int y,
                  uint8_t mods, int clicks)
{
    if (!b || !b->browser)
        return;
    cef_mouse_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.x = x;
    ev.y = y;
    ev.modifiers = cef_mods(mods);
    cef_browser_host_t *host = b->browser->get_host(b->browser);
    if (!host)
        return;
    if (action == CT_MOUSE_MOVE) {
        host->send_mouse_move_event(host, &ev, 0);
        return;
    }
    cef_mouse_button_type_t btn = button == 1 ? MBT_LEFT
                                  : button == 2 ? MBT_MIDDLE
                                                : MBT_RIGHT;
    host->send_mouse_click_event(host, &ev, btn,
                                 action == CT_MOUSE_RELEASE ? 1 : 0,
                                 clicks > 0 ? clicks : 1);
}

void ct_cef_wheel(CtCefBrowser *b, int x, int y, float delta_x, float delta_y)
{
    if (!b || !b->browser)
        return;
    cef_mouse_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.x = x;
    ev.y = y;
    cef_browser_host_t *host = b->browser->get_host(b->browser);
    if (host)
        host->send_mouse_wheel_event(host, &ev, (int)delta_x,
                                     (int)delta_y);
}

#else /* !CTERM_HAVE_CEF */

int ct_cef_subprocess(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    return -1;
}

bool ct_cef_init(char *err, size_t errsz)
{
    snprintf(err, errsz, "CEF support not compiled in");
    return false;
}

void ct_cef_shutdown(void) {}
void ct_cef_pump(void) {}
CtCefBrowser *ct_cef_spawn(const char *url, const CtBrowserCallbacks *cb,
                           void *user, char *err, size_t errsz)
{
    (void)url;
    (void)cb;
    (void)user;
    snprintf(err, errsz, "CEF support not compiled in");
    return NULL;
}
void ct_cef_destroy(CtCefBrowser *b) { (void)b; }
void ct_cef_resize(CtCefBrowser *b, int w, int h) { (void)b; (void)w; (void)h; }
void ct_cef_navigate(CtCefBrowser *b, const char *url) { (void)b; (void)url; }
void ct_cef_command(CtCefBrowser *b, const char *cmd) { (void)b; (void)cmd; }
bool ct_cef_key(CtCefBrowser *b, uint32_t keysym, uint8_t mods, bool pressed,
                bool repeat)
{
    (void)b; (void)keysym; (void)mods; (void)pressed; (void)repeat;
    return false;
}
void ct_cef_text(CtCefBrowser *b, const char *utf8) { (void)b; (void)utf8; }
void ct_cef_paste(CtCefBrowser *b, const char *utf8) { (void)b; (void)utf8; }
void ct_cef_mouse(CtCefBrowser *b, int action, int button, int x, int y,
                  uint8_t mods, int clicks)
{
    (void)b; (void)action; (void)button; (void)x; (void)y; (void)mods;
    (void)clicks;
}
void ct_cef_wheel(CtCefBrowser *b, int x, int y, float dx, float dy)
{
    (void)b; (void)x; (void)y; (void)dx; (void)dy;
}

#endif
