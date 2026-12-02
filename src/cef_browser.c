#include "dtm/cef_browser.h"
#include "dtm/input.h"
#include "dtm/keymap.h"
#include "dtm/pane.h"

#ifdef DTM_HAVE_CEF

#include "include/cef_api_versions.h"
#define CEF_API_VERSION CEF_API_VERSION_999999

#include "include/capi/cef_app_capi.h"
#include "include/capi/cef_browser_capi.h"
#include "include/capi/cef_client_capi.h"
#include "include/capi/cef_command_line_capi.h"
#include "include/capi/cef_display_handler_capi.h"
#include "include/capi/cef_frame_capi.h"
#include "include/capi/cef_life_span_handler_capi.h"
#include "include/capi/cef_load_handler_capi.h"
#include "include/capi/cef_render_handler_capi.h"
#include "include/internal/cef_string.h"
#include "include/internal/cef_string_types.h"
#include "include/internal/cef_types.h"
#include "include/internal/cef_types_geometry.h"
#include "include/internal/cef_types.h"
#include "include/internal/cef_types_linux.h"

#include <dlfcn.h>
#include <unistd.h>
#include <sys/stat.h>
#include <pthread.h>
#include <signal.h>
#include <sys/prctl.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef const char *(*fn_cef_api_hash)(int, int);
typedef int (*fn_cef_execute_process)(const cef_main_args_t *, cef_app_t *,
                                      void *);
typedef int (*fn_cef_initialize)(const cef_main_args_t *, const cef_settings_t *,
                                 cef_app_t *, void *);
typedef void (*fn_cef_shutdown)(void);
typedef void (*fn_cef_do_message_loop_work)(void);
typedef int (*fn_utf8_to_utf16)(const char *, size_t, cef_string_t *);
typedef int (*fn_utf16_to_utf8)(const char16_t *, size_t, cef_string_utf8_t *);
typedef int (*fn_create_browser)(
    const cef_window_info_t *, cef_client_t *, const cef_string_t *,
    const cef_browser_settings_t *, cef_dictionary_value_t *,
    cef_request_context_t *);

static void *cef_lib;
static fn_cef_api_hash p_api_hash;
static fn_cef_execute_process p_execute_process;
static fn_cef_initialize p_initialize;
static fn_cef_shutdown p_shutdown;
static fn_cef_do_message_loop_work p_do_work;
static fn_utf8_to_utf16 p_str_conv;
static fn_utf16_to_utf8 p_utf16_to_utf8;
static fn_create_browser p_create;
static bool cef_ok;
static char cef_lib_path[700];
static char cef_res_path[700];
static const DtmConfig *g_cef_cfg;
static int g_argc;
static char **g_argv;
static pthread_t g_cef_thread;

static int cef_log_severity_cfg(void)
{
    const char *s = g_cef_cfg ? g_cef_cfg->cef_log_severity : NULL;
    if (!s || !*s)
        return LOGSEVERITY_WARNING;
    if (!strcasecmp(s, "verbose") || !strcasecmp(s, "debug"))
        return LOGSEVERITY_VERBOSE;
    if (!strcasecmp(s, "info"))
        return LOGSEVERITY_INFO;
    if (!strcasecmp(s, "error"))
        return LOGSEVERITY_ERROR;
    if (!strcasecmp(s, "disable") || !strcasecmp(s, "none") ||
        !strcasecmp(s, "off"))
        return LOGSEVERITY_DISABLE;
    if (!strcasecmp(s, "default"))
        return LOGSEVERITY_DEFAULT;
    return LOGSEVERITY_WARNING;
}

/* 0xAARRGGBB for CEF */
static uint32_t cef_bg_color_cfg(void)
{
    DtmColor c = dtm_color_hex(g_cef_cfg ? g_cef_cfg->cef_background : NULL,
                             DTM_RGB(255, 255, 255));
    return ((uint32_t)c.a << 24) | ((uint32_t)c.r << 16) |
           ((uint32_t)c.g << 8) | (uint32_t)c.b;
}
static pthread_mutex_t g_init_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_init_cond = PTHREAD_COND_INITIALIZER;
static int g_cef_state; /* 0 none, 1 starting, 2 ready, 3 failed */
static atomic_bool g_cef_quit;
static pthread_mutex_t g_list_lock = PTHREAD_MUTEX_INITIALIZER;

typedef struct { cef_app_t app; atomic_int rc; } MyApp;
typedef struct {
    cef_client_t client;
    atomic_int rc;
    struct DtmCefBrowser *b;
} MyClient;
typedef struct {
    cef_render_handler_t rh;
    atomic_int rc;
    struct DtmCefBrowser *b;
} MyRH;
typedef struct {
    cef_display_handler_t dh;
    atomic_int rc;
    struct DtmCefBrowser *b;
} MyDH;
typedef struct {
    cef_life_span_handler_t lh;
    atomic_int rc;
    struct DtmCefBrowser *b;
} MyLH;
typedef struct {
    cef_load_handler_t loh;
    atomic_int rc;
    struct DtmCefBrowser *b;
} MyLOH;

struct DtmCefBrowser {
    DtmBrowserCallbacks cb;
    void *user;
    cef_browser_t *browser;
    MyClient *client;
    MyRH *rh;
    MyDH *dh;
    MyLH *lh;
    MyLOH *loh;
    int w, h;
    int applied_w, applied_h;
    bool closing;
    bool created;
    bool client_closed;
    struct DtmCefBrowser *next;

    /* bridge: CEF callbacks run on CEF's UI thread, the app drains on the
     * main thread */
    pthread_mutex_t lock;
    uint8_t *frame;      /* BGRA, owned by the CEF thread */
    int fw, fh;
    char title[600];
    bool title_dirty;
    char address[600];
    bool addr_dirty;
    char status[600];
    bool status_dirty;
    char popup_url[600];
    bool popup_dirty;
    char pending_url[600];
};

#define RC_FUNCS(NAME, TYPE)                                                  \
    static void CEF_CALLBACK NAME##_add(cef_base_ref_counted_t *s)            \
    {                                                                         \
        atomic_fetch_add(&((TYPE *)s)->rc, 1);                                \
    }                                                                         \
    static int CEF_CALLBACK NAME##_release(cef_base_ref_counted_t *s)         \
    {                                                                         \
        TYPE *w = (TYPE *)s;                                                  \
        if (atomic_fetch_sub(&w->rc, 1) - 1 == 0) {                           \
            free(w);                                                          \
            return 1;                                                         \
        }                                                                     \
        return 0;                                                             \
    }                                                                         \
    static int CEF_CALLBACK NAME##_has_one(cef_base_ref_counted_t *s)         \
    {                                                                         \
        return atomic_load(&((TYPE *)s)->rc) == 1;                            \
    }                                                                         \
    static int CEF_CALLBACK NAME##_has_at_least_one(cef_base_ref_counted_t *s) \
    {                                                                         \
        return atomic_load(&((TYPE *)s)->rc) >= 1;                            \
    }

RC_FUNCS(app, MyApp)
RC_FUNCS(client, MyClient)
RC_FUNCS(rh, MyRH)
RC_FUNCS(dh, MyDH)
RC_FUNCS(lh, MyLH)
RC_FUNCS(loh, MyLOH)

#define INIT_BASE(TYPE, WRAP, NAME)                                           \
    do {                                                                      \
        (WRAP)->TYPE.base.size = sizeof((WRAP)->TYPE);                        \
        (WRAP)->TYPE.base.add_ref = NAME##_add;                               \
        (WRAP)->TYPE.base.release = NAME##_release;                           \
        (WRAP)->TYPE.base.has_one_ref = NAME##_has_one;                       \
        (WRAP)->TYPE.base.has_at_least_one_ref = NAME##_has_at_least_one;     \
        atomic_store(&(WRAP)->rc, 1);                                         \
    } while (0)

/* ------------------------------------------------------------- dlopen glue */

static void absolutize(char *path, size_t cap)
{
    char tmp[700];
    if (!path[0])
        return;
    if (path[0] == '/') {
        snprintf(tmp, sizeof tmp, "%.689s", path);
    } else {
        char cwd[300] = ".";
        getcwd(cwd, sizeof cwd);
        snprintf(tmp, sizeof tmp, "%.290s/%.390s", cwd, path);
    }
    char rp[700];
    if (realpath(tmp, rp))
        snprintf(path, cap, "%.689s", rp);
    else
        snprintf(path, cap, "%.689s", tmp);
}

static bool file_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

static bool cef_resolve_paths(char *err, size_t errsz)
{
    char root[700] = {0}, lib[700] = {0}, res[700] = {0};
    const char *env;

    if ((env = getenv("DTM_CEF_ROOT")) && *env)
        snprintf(root, sizeof root, "%.680s", env);
    else if (g_cef_cfg && g_cef_cfg->cef_root[0])
        snprintf(root, sizeof root, "%.680s", g_cef_cfg->cef_root);
    if ((env = getenv("DTM_CEF_LIBRARY")) && *env)
        snprintf(lib, sizeof lib, "%.680s", env);
    else if (g_cef_cfg && g_cef_cfg->cef_library[0])
        snprintf(lib, sizeof lib, "%.680s", g_cef_cfg->cef_library);
    if ((env = getenv("DTM_CEF_RESOURCES")) && *env)
        snprintf(res, sizeof res, "%.680s", env);
    else if (g_cef_cfg && g_cef_cfg->cef_resources[0])
        snprintf(res, sizeof res, "%.680s", g_cef_cfg->cef_resources);

    absolutize(root, sizeof root);
    absolutize(lib, sizeof lib);
    absolutize(res, sizeof res);

    if (lib[0]) {
        snprintf(cef_lib_path, sizeof cef_lib_path, "%.689s", lib);
    } else {
        /* try both the distro layout and the flat layout */
        char cand[1400];
        if (root[0])
            snprintf(cand, sizeof cand, "%s/Release/libcef.so", root);
        else
            snprintf(cand, sizeof cand, "./cef/libcef.so");
        if (file_exists(cand)) {
            absolutize(cand, sizeof cand);
            snprintf(cef_lib_path, sizeof cef_lib_path, "%.689s", cand);
        } else if (root[0]) {
            snprintf(cand, sizeof cand, "%s/libcef.so", root);
            if (file_exists(cand)) {
                absolutize(cand, sizeof cand);
                snprintf(cef_lib_path, sizeof cef_lib_path, "%.689s", cand);
            } else {
                snprintf(cef_lib_path, sizeof cef_lib_path, "%.689s", cand);
            }
        } else {
            absolutize(cand, sizeof cand);
            snprintf(cef_lib_path, sizeof cef_lib_path, "%.689s", cand);
        }
    }

    if (res[0]) {
        snprintf(cef_res_path, sizeof cef_res_path, "%.689s", res);
    } else if (root[0]) {
        char cand[1400];
        snprintf(cand, sizeof cand, "%s/Resources", root);
        if (file_exists(cand))
            snprintf(cef_res_path, sizeof cef_res_path, "%.689s", cand);
        else
            snprintf(cef_res_path, sizeof cef_res_path, "%.689s", root);
    } else {
        char cand[1400] = "./cef";
        absolutize(cand, sizeof cand);
        snprintf(cef_res_path, sizeof cef_res_path, "%.689s", cand);
    }

    /* children re-exec this binary: pass the resolved paths via env so they
     * use the same library/resources even without the config file. */
    setenv("DTM_CEF_LIBRARY", cef_lib_path, 1);
    setenv("DTM_CEF_RESOURCES", cef_res_path, 1);

    cef_lib = dlopen(cef_lib_path, RTLD_NOW | RTLD_GLOBAL);
    if (!cef_lib) {
        snprintf(err, errsz,
                 "cannot load %s: %s (set cef.library/cef.resources in the "
                 "config or DTM_CEF_LIBRARY/DTM_CEF_RESOURCES/DTM_CEF_ROOT)",
                 cef_lib_path, dlerror());
        return false;
    }
    p_api_hash = (fn_cef_api_hash)dlsym(cef_lib, "cef_api_hash");
    p_execute_process =
        (fn_cef_execute_process)dlsym(cef_lib, "cef_execute_process");
    p_initialize = (fn_cef_initialize)dlsym(cef_lib, "cef_initialize");
    p_shutdown = (fn_cef_shutdown)dlsym(cef_lib, "cef_shutdown");
    p_do_work =
        (fn_cef_do_message_loop_work)dlsym(cef_lib, "cef_do_message_loop_work");
    p_str_conv =
        (fn_utf8_to_utf16)dlsym(cef_lib, "cef_string_utf8_to_utf16");
    p_utf16_to_utf8 =
        (fn_utf16_to_utf8)dlsym(cef_lib, "cef_string_utf16_to_utf8");
    p_create = (fn_create_browser)dlsym(
        cef_lib, "cef_browser_host_create_browser");
    if (!p_api_hash || !p_execute_process || !p_initialize || !p_shutdown ||
        !p_do_work || !p_str_conv || !p_utf16_to_utf8 || !p_create) {
        snprintf(err, errsz, "%s is missing CEF exports", cef_lib_path);
        return false;
    }
    /* Lock in the API version before any other CEF call. */
    p_api_hash(CEF_API_VERSION, 0);
    return true;
}

/* ------------------------------------------------------------------ app */

static void app_on_before_cmdline(struct _cef_app_t *self,
                                  const cef_string_t *process_type,
                                  cef_command_line_t *command_line)
{
    (void)self;
    (void)process_type;
    static const char *const switches[] = {
        "disable-gpu", "disable-gpu-compositing",
    };
    for (size_t i = 0; i < sizeof switches / sizeof switches[0]; i++) {
        cef_string_t sw;
        memset(&sw, 0, sizeof sw);
        p_str_conv(switches[i], strlen(switches[i]), &sw);
        command_line->append_switch(command_line, &sw);
    }
    {
        cef_string_t name, value;
        memset(&name, 0, sizeof name);
        memset(&value, 0, sizeof value);
        p_str_conv("disable-features", 16, &name);
        p_str_conv("WebContentsForceDark,AutoDarkMode", 34, &value);
        command_line->append_switch_with_value(command_line, &name, &value);
        p_str_conv("ozone-platform", 14, &name);
        p_str_conv("headless", 8, &value);
        command_line->append_switch_with_value(command_line, &name, &value);
    }
    if (g_cef_cfg && g_cef_cfg->cef_proxy[0]) {
        cef_string_t name, value;
        memset(&name, 0, sizeof name);
        memset(&value, 0, sizeof value);
        p_str_conv("proxy-server", 12, &name);
        p_str_conv(g_cef_cfg->cef_proxy, strlen(g_cef_cfg->cef_proxy), &value);
        command_line->append_switch_with_value(command_line, &name, &value);
    }
}

void dtm_cef_set_config(const DtmConfig *cfg)
{
    g_cef_cfg = cfg;
}

int dtm_cef_subprocess(int argc, char **argv)
{
    g_argc = argc;
    g_argv = argv;
    /* CEF child process (--type=...): never outlive the browser process,
     * even if Chromium's own IPC teardown fails. The browser itself has no
     * --type and exits normally. */
    for (int i = 1; i < argc; i++) {
        if (strncmp(argv[i], "--type=", 7) == 0) {
            prctl(PR_SET_PDEATHSIG, SIGKILL);
            break;
        }
    }
    /* Minimal child path: the switches are inherited from the parent's
     * command line, so no app handler is needed here. Only dlopen, the API
     * hash lock-in and execute_process run in subprocesses. */
    const char *lib = getenv("DTM_CEF_LIBRARY");
    if (!lib || !*lib)
        lib = "./cef/libcef.so";
    void *h = dlopen(lib, RTLD_NOW | RTLD_GLOBAL);
    if (!h)
        return -1;
    fn_cef_api_hash hash = (fn_cef_api_hash)dlsym(h, "cef_api_hash");
    fn_cef_execute_process exec =
        (fn_cef_execute_process)dlsym(h, "cef_execute_process");
    if (!hash || !exec)
        return -1;
    hash(CEF_API_VERSION, 0);
    /* the library may access a larger cef_main_args_t than the shipped
     * headers declare; pass a padded zeroed block */
    union {
        cef_main_args_t a;
        unsigned char pad[512];
    } args;
    memset(&args, 0, sizeof args);
    args.a.argc = argc;
    args.a.argv = argv;
    int rc = exec(&args.a, NULL, NULL);
    /* rc < 0: browser process (no --type flag), continue normal startup.
     * rc >= 0: subprocess finished. Some fork children (utility types
     * spawned by the zygote without exec) return through this frame with a
     * stack guard deliberately re-randomized after the fork
     * (--change-stack-guard-on-fork), so a normal return would trip
     * __stack_chk_fail against the stale canary. _exit also skips
     * atexit/destructors, which is right for subprocesses. */
    if (rc >= 0)
        _exit(rc);
    return rc;
}

static DtmCefBrowser *g_browsers;

/* CEF lives entirely on g_cef_thread: cef_initialize runs there (making it
 * CEF's UI thread) and the message loop is pumped there. The application's
 * main thread never blocks on CEF, so a hung browser cannot hang dtm. */
static void *cef_thread_main(void *arg)
{
    (void)arg;
    union {
        cef_main_args_t a;
        unsigned char pad[512];
    } args;
    memset(&args, 0, sizeof args);
    args.a.argc = g_argc;
    args.a.argv = g_argv;
    MyApp *app = calloc(1, sizeof *app);
    INIT_BASE(app, app, app);
    app->app.on_before_command_line_processing = app_on_before_cmdline;

    /* padded zeroed block: the library may use a larger settings layout */
    cef_settings_t *settings = calloc(1, 4096);
    settings->size = sizeof *settings;
    settings->no_sandbox = getenv("DTM_CEF_SANDBOX") ? 0 : 1;
    settings->windowless_rendering_enabled = 1;
    settings->external_message_pump = 0;
    settings->multi_threaded_message_loop = 0;
    settings->log_severity = cef_log_severity_cfg();
    settings->background_color = cef_bg_color_cfg();
    char cache[700];
    if (g_cef_cfg && g_cef_cfg->cef_cache_path[0])
        snprintf(cache, sizeof cache, "%.680s", g_cef_cfg->cef_cache_path);
    else
        snprintf(cache, sizeof cache, "/tmp/dtm-cef-%d", (int)getpid());
    p_str_conv(cache, strlen(cache), &settings->root_cache_path);
    if (g_cef_cfg && g_cef_cfg->cef_user_agent[0])
        p_str_conv(g_cef_cfg->cef_user_agent,
                   strlen(g_cef_cfg->cef_user_agent), &settings->user_agent);
    p_str_conv(cef_res_path, strlen(cef_res_path),
               &settings->resources_dir_path);
    char locales[700];
    snprintf(locales, sizeof locales, "%.680s/locales", cef_res_path);
    p_str_conv(locales, strlen(locales), &settings->locales_dir_path);

    int rc = p_initialize(&args.a, settings, &app->app, NULL);
    free(settings);
    if (rc < 0) {
        DTM_WARN("cef: initialize failed (rc %d); see debug.log", rc);
        pthread_mutex_lock(&g_init_lock);
        g_cef_state = 3;
        pthread_cond_broadcast(&g_init_cond);
        pthread_mutex_unlock(&g_init_lock);
        return NULL;
    }
    cef_ok = true;
    DTM_LOG("cef: initialized (lib=%s resources=%s)", cef_lib_path,
           cef_res_path);
    pthread_mutex_lock(&g_init_lock);
    g_cef_state = 2;
    pthread_cond_broadcast(&g_init_cond);
    pthread_mutex_unlock(&g_init_lock);

    while (!atomic_load(&g_cef_quit)) {
        p_do_work();
        /* apply pending resizes on the UI thread */
        pthread_mutex_lock(&g_list_lock);
        for (DtmCefBrowser *b = g_browsers; b; b = b->next) {
            pthread_mutex_lock(&b->lock);
            cef_browser_t *browser = NULL;
            bool need = false;
            if (b->created && !b->closing &&
                (b->w != b->applied_w || b->h != b->applied_h)) {
                browser = b->browser;
                b->applied_w = b->w;
                b->applied_h = b->h;
                need = true;
            }
            pthread_mutex_unlock(&b->lock);
            if (need && browser) {
                cef_browser_host_t *host = browser->get_host(browser);
                if (host) {
                    host->was_resized(host);
                    host->invalidate(host, PET_VIEW);
                }
            }
        }
        pthread_mutex_unlock(&g_list_lock);
        usleep(4000);
    }
    p_shutdown();
    cef_ok = false;
    return NULL;
}

bool dtm_cef_init(char *err, size_t errsz)
{
    if (cef_ok)
        return true;
    pthread_mutex_lock(&g_init_lock);
    if (g_cef_state == 2) {
        pthread_mutex_unlock(&g_init_lock);
        return true;
    }
    if (g_cef_state == 1) {
        pthread_mutex_unlock(&g_init_lock);
        return true; /* thread starting; spawn waits on the cond */
    }
    if (!cef_lib) {
        pthread_mutex_unlock(&g_init_lock);
        if (!cef_resolve_paths(err, errsz))
            return false;
        pthread_mutex_lock(&g_init_lock);
    }
    if (g_cef_state == 0) {
        g_cef_state = 1;
        atomic_store(&g_cef_quit, false);
        if (pthread_create(&g_cef_thread, NULL, cef_thread_main, NULL) != 0) {
            g_cef_state = 3;
            pthread_mutex_unlock(&g_init_lock);
            snprintf(err, errsz, "cannot start CEF thread");
            return false;
        }
    }
    pthread_mutex_unlock(&g_init_lock);
    return true;
}

static bool wait_cef_ready(void)
{
    pthread_mutex_lock(&g_init_lock);
    uint64_t deadline = dtm_now_ms() + 15000;
    while (g_cef_state == 1 && dtm_now_ms() < deadline) {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_nsec += 50 * 1000000L;
        if (ts.tv_nsec >= 1000000000L) {
            ts.tv_nsec -= 1000000000L;
            ts.tv_sec += 1;
        }
        pthread_cond_timedwait(&g_init_cond, &g_init_lock, &ts);
    }
    int state = g_cef_state;
    pthread_mutex_unlock(&g_init_lock);
    return state == 2;
}

void dtm_cef_shutdown(void)
{
    if (!cef_ok)
        return;
    atomic_store(&g_cef_quit, true);
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += 3;
    if (pthread_timedjoin_np(g_cef_thread, NULL, &ts) != 0)
        pthread_detach(g_cef_thread);
}

static DtmCefBrowser *g_browsers;

void dtm_cef_pump(void)
{
    pthread_mutex_lock(&g_list_lock);
    DtmCefBrowser *b = g_browsers;
    while (b) {
        /* Callbacks must run without the list lock: they can spawn new
         * browsers (dtm_cef_spawn takes it) or destroy views. */
        DtmCefBrowser *next = b->next;
        uint8_t *frame = NULL;
        int fw = 0, fh = 0;
        char title[600] = {0}, address[600] = {0}, status[600] = {0};
        char popup[600] = {0};
        bool t = false, a = false, st = false, pp = false;
        pthread_mutex_lock(&b->lock);
        frame = b->frame;
        b->frame = NULL;
        fw = b->fw;
        fh = b->fh;
        if (b->title_dirty) {
            snprintf(title, sizeof title, "%s", b->title);
            b->title_dirty = false;
            t = true;
        }
        if (b->addr_dirty) {
            snprintf(address, sizeof address, "%s", b->address);
            b->addr_dirty = false;
            a = true;
        }
        if (b->status_dirty) {
            snprintf(status, sizeof status, "%s", b->status);
            b->status_dirty = false;
            st = true;
        }
        if (b->popup_dirty) {
            snprintf(popup, sizeof popup, "%s", b->popup_url);
            b->popup_dirty = false;
            pp = popup[0] != '\0';
        }
        pthread_mutex_unlock(&b->lock);
        pthread_mutex_unlock(&g_list_lock);

        if (t && b->cb.on_title)
            b->cb.on_title(b->user, title);
        if (a && b->cb.on_address)
            b->cb.on_address(b->user, address);
        if (st && b->cb.on_status)
            b->cb.on_status(b->user, status);
        if (pp && b->cb.on_popup)
            b->cb.on_popup(b->user, popup);
        if (frame && fw > 0 && fh > 0 && b->cb.on_frame) {
            size_t n = (size_t)fw * (size_t)fh;
            uint8_t *rgba = malloc(n * 4);
            if (rgba) {
                for (size_t i = 0; i < n; i++) {
                    rgba[i * 4 + 0] = frame[i * 4 + 2];
                    rgba[i * 4 + 1] = frame[i * 4 + 1];
                    rgba[i * 4 + 2] = frame[i * 4 + 0];
                    rgba[i * 4 + 3] = frame[i * 4 + 3];
                }
                b->cb.on_frame(b->user, rgba, fw, fh);
                free(rgba);
            }
        }
        free(frame);

        pthread_mutex_lock(&g_list_lock);
        b = next;
    }
    pthread_mutex_unlock(&g_list_lock);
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
        if (u8.dtor)
            u8.dtor(u8.str);
    }
}

static void rh_get_view_rect(struct _cef_render_handler_t *self,
                             struct _cef_browser_t *browser,
                             cef_rect_t *rect)
{
    (void)browser;
    DtmCefBrowser *b = ((MyRH *)self)->b;
    rect->x = 0;
    rect->y = 0;
    rect->width = b->w > 0 ? b->w : 800;
    rect->height = b->h > 0 ? b->h : 600;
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

static void rh_on_paint(struct _cef_render_handler_t *self,
                        struct _cef_browser_t *browser,
                        cef_paint_element_type_t type, size_t dirtyRectsCount,
                        const cef_rect_t *dirtyRects, const void *buffer,
                        int width, int height)
{
    (void)dirtyRectsCount;
    (void)dirtyRects;
    DtmCefBrowser *b = ((MyRH *)self)->b;

    if (browser)
        browser->base.release(&browser->base);
    if (type != PET_VIEW || !buffer || width <= 0 || height <= 0)
        return;
    pthread_mutex_lock(&b->lock);
    if (b->closing) {
        pthread_mutex_unlock(&b->lock);
        return;
    }
    size_t n = (size_t)width * (size_t)height;
    uint8_t *copy = malloc(n * 4);
    if (copy) {
        memcpy(copy, buffer, n * 4);
        free(b->frame);
        b->frame = copy;
        b->fw = width;
        b->fh = height;
    }
    pthread_mutex_unlock(&b->lock);
}

static void dh_on_address_change(struct _cef_display_handler_t *self,
                                 struct _cef_browser_t *browser,
                                 struct _cef_frame_t *frame,
                                 const cef_string_t *url)
{
    DtmCefBrowser *b = ((MyDH *)self)->b;
    char buf[1024] = {0};
    str16_to_utf8(url, buf, sizeof buf);
    if (frame) {
        int main = frame->is_main(frame);
        frame->base.release(&frame->base);
        if (!main)
            goto done;
    }
    pthread_mutex_lock(&b->lock);
    if (buf[0] && !b->closing) {
        snprintf(b->address, sizeof b->address, "%.590s", buf);
        b->addr_dirty = true;
    }
    pthread_mutex_unlock(&b->lock);
done:
    if (browser)
        browser->base.release(&browser->base);
}

static void dh_on_title_change(struct _cef_display_handler_t *self,
                               struct _cef_browser_t *browser,
                               const cef_string_t *title)
{
    DtmCefBrowser *b = ((MyDH *)self)->b;
    char buf[1024] = {0};
    str16_to_utf8(title, buf, sizeof buf);
    pthread_mutex_lock(&b->lock);
    if (buf[0] && !b->closing) {
        snprintf(b->title, sizeof b->title, "%.590s", buf);
        b->title_dirty = true;
    }
    pthread_mutex_unlock(&b->lock);
    if (browser)
        browser->base.release(&browser->base);
}

static void lh_on_after_created(struct _cef_life_span_handler_t *self,
                                struct _cef_browser_t *browser)
{
    DtmCefBrowser *b = ((MyLH *)self)->b;
    pthread_mutex_lock(&b->lock);
    if (b->closing) {
        pthread_mutex_unlock(&b->lock);
        if (browser)
            browser->base.release(&browser->base);
        return;
    }
    b->browser = browser;
    b->created = true;
    b->applied_w = b->w;
    b->applied_h = b->h;
    char url[600] = {0};
    if (b->pending_url[0]) {
        snprintf(url, sizeof url, "%.590s", b->pending_url);
        b->pending_url[0] = '\0';
    }
    pthread_mutex_unlock(&b->lock);

    cef_browser_host_t *host = browser->get_host(browser);
    if (host) {
        host->was_hidden(host, 0);
        host->was_resized(host);
        host->invalidate(host, PET_VIEW);
    }
    if (url[0])
        dtm_cef_navigate(b, url);
    /* keep CEF's reference: b->browser owns it and it is released in
     * on_before_close */
}

static void lh_on_before_close(struct _cef_life_span_handler_t *self,
                               struct _cef_browser_t *browser)
{
    DtmCefBrowser *b = ((MyLH *)self)->b;
    b->client_closed = true;
    pthread_mutex_lock(&b->lock);
    b->closing = true;
    b->browser = NULL;
    pthread_mutex_unlock(&b->lock);
    if (browser)
        browser->base.release(&browser->base);
}

static int lh_on_before_popup(struct _cef_life_span_handler_t *self,
                              struct _cef_browser_t *browser,
                              struct _cef_frame_t *frame, int popup_id,
                              const cef_string_t *target_url,
                              const cef_string_t *target_frame_name,
                              cef_window_open_disposition_t target_disposition,
                              int user_gesture,
                              const cef_popup_features_t *popupFeatures,
                              struct _cef_window_info_t *windowInfo,
                              struct _cef_client_t **client,
                              struct _cef_browser_settings_t *settings,
                              struct _cef_dictionary_value_t **extra_info,
                              int *no_javascript_access)
{
    (void)browser;
    (void)frame;
    (void)popup_id;
    (void)target_frame_name;
    (void)target_disposition;
    (void)popupFeatures;
    (void)windowInfo;
    (void)client;
    (void)settings;
    (void)extra_info;
    (void)no_javascript_access;
    DtmCefBrowser *b = ((MyLH *)self)->b;
    /* Never create a separate OS window: cancel and, for real clicks, hand
     * the URL to the app so it can open a pane next to this one. */
    if (user_gesture && (!g_cef_cfg || g_cef_cfg->cef_popup_panes)) {
        pthread_mutex_lock(&b->lock);
        str16_to_utf8(target_url, b->popup_url, sizeof b->popup_url);
        b->popup_dirty = b->popup_url[0] != '\0';
        pthread_mutex_unlock(&b->lock);
    }
    return 1;
}

static void loh_on_load_error(struct _cef_load_handler_t *self,
                              struct _cef_browser_t *browser,
                              struct _cef_frame_t *frame,
                              cef_errorcode_t errorCode,
                              const cef_string_t *errorText,
                              const cef_string_t *failedUrl)
{
    DtmCefBrowser *b = ((MyLOH *)self)->b;
    char buf[1024] = {0};
    str16_to_utf8(errorText, buf, sizeof buf);
    pthread_mutex_lock(&b->lock);
    if (buf[0] && !b->closing) {
        snprintf(b->status, sizeof b->status, "%.590s", buf);
        b->status_dirty = true;
    }
    pthread_mutex_unlock(&b->lock);
    if (frame)
        frame->base.release(&frame->base);
    if (browser)
        browser->base.release(&browser->base);
}

static cef_render_handler_t *get_render_handler(struct _cef_client_t *self)
{
    MyRH *rh = ((MyClient *)self)->b->rh;
    if (rh)
        rh_add(&rh->rh.base);
    return &rh->rh;
}

static cef_display_handler_t *get_display_handler(struct _cef_client_t *self)
{
    MyDH *dh = ((MyClient *)self)->b->dh;
    if (dh)
        dh_add(&dh->dh.base);
    return &dh->dh;
}

static cef_life_span_handler_t *
get_life_span_handler(struct _cef_client_t *self)
{
    MyLH *lh = ((MyClient *)self)->b->lh;
    if (lh)
        lh_add(&lh->lh.base);
    return &lh->lh;
}

static cef_load_handler_t *get_load_handler(struct _cef_client_t *self)
{
    MyLOH *loh = ((MyClient *)self)->b->loh;
    if (loh)
        loh_add(&loh->loh.base);
    return &loh->loh;
}

/* ---------------------------------------------------------------- browser */

static void str_to_cef(const char *s, cef_string_t *out)
{
    memset(out, 0, sizeof *out);
    if (s)
        p_str_conv(s, strlen(s), out);
}

DtmCefBrowser *dtm_cef_spawn(const char *url, const DtmBrowserCallbacks *cb,
                           void *user, char *err, size_t errsz)
{
    if (!cef_ok && !dtm_cef_init(err, errsz))
        return NULL;
    if (!wait_cef_ready()) {
        snprintf(err, errsz, "CEF failed to initialize (see log)");
        return NULL;
    }

    DtmCefBrowser *b = calloc(1, sizeof *b);
    if (!b) {
        snprintf(err, errsz, "out of memory");
        return NULL;
    }
    b->cb = *cb;
    b->user = user;
    b->w = 800;
    b->h = 600;
    pthread_mutex_init(&b->lock, NULL);

    b->client = calloc(1, sizeof *b->client);
    b->rh = calloc(1, sizeof *b->rh);
    b->dh = calloc(1, sizeof *b->dh);
    b->lh = calloc(1, sizeof *b->lh);
    b->loh = calloc(1, sizeof *b->loh);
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
    b->client->b = b;
    b->rh->b = b;
    b->dh->b = b;
    b->lh->b = b;
    b->loh->b = b;

    INIT_BASE(client, b->client, client);
    INIT_BASE(rh, b->rh, rh);
    INIT_BASE(dh, b->dh, dh);
    INIT_BASE(lh, b->lh, lh);
    INIT_BASE(loh, b->loh, loh);

    b->client->client.get_render_handler = get_render_handler;
    b->client->client.get_display_handler = get_display_handler;
    b->client->client.get_life_span_handler = get_life_span_handler;
    b->client->client.get_load_handler = get_load_handler;

    b->rh->rh.get_view_rect = rh_get_view_rect;
    b->rh->rh.get_screen_point = rh_get_screen_point;
    b->rh->rh.get_screen_info = rh_get_screen_info;
    b->rh->rh.on_popup_show = rh_on_popup_show;
    b->rh->rh.on_popup_size = rh_on_popup_size;
    b->rh->rh.on_paint = rh_on_paint;

    b->dh->dh.on_address_change = dh_on_address_change;
    b->dh->dh.on_title_change = dh_on_title_change;

    b->lh->lh.on_after_created = lh_on_after_created;
    b->lh->lh.on_before_close = lh_on_before_close;
    b->lh->lh.on_before_popup = lh_on_before_popup;

    b->loh->loh.on_load_error = loh_on_load_error;

    cef_window_info_t *winfo = calloc(1, 4096);
    cef_browser_settings_t *bset = calloc(1, 4096);
    if (!winfo || !bset) {
        free(winfo);
        free(bset);
        snprintf(err, errsz, "out of memory");
        client_release(&b->client->client.base);
        b->client = NULL;
        rh_release(&b->rh->rh.base);
        dh_release(&b->dh->dh.base);
        lh_release(&b->lh->lh.base);
        loh_release(&b->loh->loh.base);
        pthread_mutex_destroy(&b->lock);
        free(b);
        return NULL;
    }
    winfo->size = sizeof *winfo;
    winfo->windowless_rendering_enabled = 1;
    winfo->bounds.width = b->w;
    winfo->bounds.height = b->h;
    bset->size = sizeof *bset;
    bset->background_color = cef_bg_color_cfg();

    cef_string_t url_s;
    str_to_cef(url && *url ? url : "about:blank", &url_s);
    if (url && *url)
        snprintf(b->pending_url, sizeof b->pending_url, "%.590s", url);

    /* The client reference transfers to CEF; it is released when the
     * browser closes. Creation is asynchronous: the browser object arrives
     * in on_after_created on CEF's UI thread, so a hung CEF never blocks
     * the application's main loop. */
    int created = p_create(winfo, &b->client->client, &url_s, bset, NULL,
                           NULL);
    free(winfo);
    free(bset);
    if (!created) {
        snprintf(err, errsz, "cef_browser_host_create_browser failed");
        client_release(&b->client->client.base);
        b->client = NULL;
        rh_release(&b->rh->rh.base);
        dh_release(&b->dh->dh.base);
        lh_release(&b->lh->lh.base);
        loh_release(&b->loh->loh.base);
        pthread_mutex_destroy(&b->lock);
        free(b);
        return NULL;
    }
    pthread_mutex_lock(&g_list_lock);
    b->next = g_browsers;
    g_browsers = b;
    pthread_mutex_unlock(&g_list_lock);
    if (b->cb.on_title)
        b->cb.on_title(b->user, url && *url ? url : "about:blank");
    return b;
}

void dtm_cef_destroy(DtmCefBrowser *b)
{
    if (!b)
        return;
    pthread_mutex_lock(&g_list_lock);
    for (DtmCefBrowser **p = &g_browsers; *p; p = &(*p)->next) {
        if (*p == b) {
            *p = b->next;
            break;
        }
    }
    pthread_mutex_unlock(&g_list_lock);
    pthread_mutex_lock(&b->lock);
    b->closing = true;
    cef_browser_t *browser = b->browser;
    b->browser = NULL;
    pthread_mutex_unlock(&b->lock);
    memset(&b->cb, 0, sizeof b->cb);

    if (browser) {
        cef_browser_host_t *host = browser->get_host(browser);
        if (host)
            host->close_browser(host, 1);
        /* the reference kept in on_after_created is released by
         * on_before_close */
    }
    /* Wait for the CEF thread to finish on_before_close so no callback can
     * touch b afterwards. If the CEF UI thread is wedged, leak the browser
     * instead of risking a use-after-free: a hung browser must never crash
     * or hang the application. */
    for (int i = 0; i < 2000 && !b->client_closed; i++)
        usleep(1000);
    if (!b->client_closed) {
        b->closing = true;
        return;
    }
    rh_release(&b->rh->rh.base);
    dh_release(&b->dh->dh.base);
    lh_release(&b->lh->lh.base);
    loh_release(&b->loh->loh.base);
    free(b->frame);
    pthread_mutex_destroy(&b->lock);
    free(b);
}

void dtm_cef_resize(DtmCefBrowser *b, int w, int h)
{
    if (!b || w <= 0 || h <= 0)
        return;
    pthread_mutex_lock(&b->lock);
    b->w = w;
    b->h = h;
    pthread_mutex_unlock(&b->lock);
    /* WasResized must run on the CEF UI thread; the pump loop applies it */
}

void dtm_cef_navigate(DtmCefBrowser *b, const char *url)
{
    if (!b || !url || !*url)
        return;
    pthread_mutex_lock(&b->lock);
    if (!b->created || b->closing) {
        snprintf(b->pending_url, sizeof b->pending_url, "%.590s", url);
        pthread_mutex_unlock(&b->lock);
        return;
    }
    cef_browser_t *browser = b->browser;
    pthread_mutex_unlock(&b->lock);
    if (!browser)
        return;
    cef_string_t s;
    str_to_cef(url, &s);
    cef_frame_t *frame = browser->get_main_frame(browser);
    if (frame) {
        frame->load_url(frame, &s);
        frame->base.release(&frame->base);
    }
}

void dtm_cef_command(DtmCefBrowser *b, const char *cmd)
{
    if (!b || !cmd)
        return;
    pthread_mutex_lock(&b->lock);
    cef_browser_t *browser = (b->created && !b->closing) ? b->browser : NULL;
    pthread_mutex_unlock(&b->lock);
    if (!browser)
        return;
    if (!strcmp(cmd, "back"))
        browser->go_back(browser);
    else if (!strcmp(cmd, "forward"))
        browser->go_forward(browser);
    else if (!strcmp(cmd, "reload"))
        browser->reload(browser);
}

static uint32_t cef_mods(uint8_t mods)
{
    uint32_t m = 0;
    if (mods & DTM_MOD_SHIFT) m |= EVENTFLAG_SHIFT_DOWN;
    if (mods & DTM_MOD_CTRL) m |= EVENTFLAG_CONTROL_DOWN;
    if (mods & DTM_MOD_ALT) m |= EVENTFLAG_ALT_DOWN;
    if (mods & DTM_MOD_SUPER) m |= EVENTFLAG_COMMAND_DOWN;
    return m;
}

bool dtm_cef_key(DtmCefBrowser *b, uint32_t keysym, uint8_t mods, bool pressed,
                bool repeat)
{
    if (!b || keysym == 0)
        return false;
    pthread_mutex_lock(&b->lock);
    cef_browser_t *browser = (b->created && !b->closing) ? b->browser : NULL;
    pthread_mutex_unlock(&b->lock);
    if (!browser)
        return false;
    bool plain = ((keysym >= 0x20 && keysym <= 0x7e) ||
                  (keysym >= 0xa0 && keysym <= 0x10ffff)) &&
                 !(mods & (DTM_MOD_CTRL | DTM_MOD_ALT | DTM_MOD_SUPER));
    if (plain)
        return false; /* text arrives via dtm_cef_text */

    char key[16], code[32];
    int vk = 0;
    dtm_keymap_lookup(keysym, key, sizeof key, code, sizeof code, &vk);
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
    cef_browser_host_t *host = browser->get_host(browser);
    if (host)
        host->send_key_event(host, &ev);
    return true;
}

static void send_char(DtmCefBrowser *b, uint32_t cp, uint8_t mods)
{
    if (!b)
        return;
    pthread_mutex_lock(&b->lock);
    cef_browser_t *browser = (b->created && !b->closing) ? b->browser : NULL;
    pthread_mutex_unlock(&b->lock);
    if (!browser)
        return;
    cef_key_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.size = sizeof ev;
    ev.type = KEYEVENT_CHAR;
    ev.modifiers = cef_mods(mods);
    ev.character = (char16_t)cp;
    ev.unmodified_character = (char16_t)cp;
    cef_browser_host_t *host = browser->get_host(browser);
    if (host)
        host->send_key_event(host, &ev);
}

void dtm_cef_text(DtmCefBrowser *b, const char *utf8)
{
    if (!b || !utf8)
        return;
    int off = 0;
    int len = (int)strlen(utf8);
    while (off < len) {
        uint32_t cp = 0;
        int adv = dtm_utf8_decode(utf8 + off, len - off, &cp);
        if (adv <= 0)
            break;
        off += adv;
        send_char(b, cp, 0);
    }
}

void dtm_cef_paste(DtmCefBrowser *b, const char *utf8)
{
    dtm_cef_text(b, utf8);
}

void dtm_cef_mouse(DtmCefBrowser *b, int action, int button, int x, int y,
                  uint8_t mods, int clicks)
{
    if (!b)
        return;
    pthread_mutex_lock(&b->lock);
    cef_browser_t *browser = (b->created && !b->closing) ? b->browser : NULL;
    pthread_mutex_unlock(&b->lock);
    if (!browser)
        return;
    cef_mouse_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.x = x;
    ev.y = y;
    ev.modifiers = cef_mods(mods);
    cef_browser_host_t *host = browser->get_host(browser);
    if (!host)
        return;
    if (action == DTM_MOUSE_MOVE) {
        host->send_mouse_move_event(host, &ev, 0);
        return;
    }
    cef_mouse_button_type_t btn = button == 1 ? MBT_LEFT
                                  : button == 2 ? MBT_MIDDLE
                                                : MBT_RIGHT;
    host->send_mouse_click_event(host, &ev, btn,
                                 action == DTM_MOUSE_RELEASE ? 1 : 0,
                                 clicks > 0 ? clicks : 1);
}

void dtm_cef_wheel(DtmCefBrowser *b, int x, int y, float delta_x, float delta_y)
{
    if (!b)
        return;
    pthread_mutex_lock(&b->lock);
    cef_browser_t *browser = (b->created && !b->closing) ? b->browser : NULL;
    pthread_mutex_unlock(&b->lock);
    if (!browser)
        return;
    cef_mouse_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.x = x;
    ev.y = y;
    cef_browser_host_t *host = browser->get_host(browser);
    if (host)
        host->send_mouse_wheel_event(host, &ev, (int)delta_x,
                                     (int)delta_y);
}

#else /* !DTM_HAVE_CEF */

void dtm_cef_set_config(const DtmConfig *cfg)
{
    g_cef_cfg = cfg;
}

int dtm_cef_subprocess(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    return -1;
}

bool dtm_cef_init(char *err, size_t errsz)
{
    snprintf(err, errsz, "CEF support not compiled in");
    return false;
}

void dtm_cef_shutdown(void) {}
void dtm_cef_pump(void) {}
void dtm_cef_set_config(const DtmConfig *cfg) { (void)cfg; }
DtmCefBrowser *dtm_cef_spawn(const char *url, const DtmBrowserCallbacks *cb,
                           void *user, char *err, size_t errsz)
{
    (void)url;
    (void)cb;
    (void)user;
    snprintf(err, errsz, "CEF support not compiled in");
    return NULL;
}
void dtm_cef_destroy(DtmCefBrowser *b) { (void)b; }
void dtm_cef_resize(DtmCefBrowser *b, int w, int h) { (void)b; (void)w; (void)h; }
void dtm_cef_navigate(DtmCefBrowser *b, const char *url) { (void)b; (void)url; }
void dtm_cef_command(DtmCefBrowser *b, const char *cmd) { (void)b; (void)cmd; }
bool dtm_cef_key(DtmCefBrowser *b, uint32_t keysym, uint8_t mods, bool pressed,
                bool repeat)
{
    (void)b; (void)keysym; (void)mods; (void)pressed; (void)repeat;
    return false;
}
void dtm_cef_text(DtmCefBrowser *b, const char *utf8) { (void)b; (void)utf8; }
void dtm_cef_paste(DtmCefBrowser *b, const char *utf8) { (void)b; (void)utf8; }
void dtm_cef_mouse(DtmCefBrowser *b, int action, int button, int x, int y,
                  uint8_t mods, int clicks)
{
    (void)b; (void)action; (void)button; (void)x; (void)y; (void)mods;
    (void)clicks;
}
void dtm_cef_wheel(DtmCefBrowser *b, int x, int y, float dx, float dy)
{
    (void)b; (void)x; (void)y; (void)dx; (void)dy;
}

#endif
