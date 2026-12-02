#include "cterm/pane.h"

typedef struct {
    char type[24];
    CtViewFactory factory;
} ViewEntry;

static ViewEntry g_views[32];
static int g_nviews;
static bool g_views_ready;

CtPaneView *ct_view_terminal_new(CtViewHost *host, const char *arg,
                                 const CtConfig *cfg, char *err, size_t errsz);
CtPaneView *ct_view_picture_new(CtViewHost *host, const char *arg,
                                const CtConfig *cfg, char *err, size_t errsz);
CtPaneView *ct_view_dummy_new(CtViewHost *host, const char *arg,
                              const CtConfig *cfg, char *err, size_t errsz);
CtPaneView *ct_view_browser_new(CtViewHost *host, const char *arg,
                                const CtConfig *cfg, char *err,
                                size_t errsz);
CtPaneView *ct_view_cef_new(CtViewHost *host, const char *arg,
                            const CtConfig *cfg, char *err, size_t errsz);
CtPaneView *ct_view_greeting_new(CtViewHost *host, const char *arg,
                                 const CtConfig *cfg, char *err, size_t errsz);

bool ct_views_register(const char *type, CtViewFactory factory)
{
    if (!type || !*type || !factory)
        return false;
    for (int i = 0; i < g_nviews; i++) {
        if (strcmp(g_views[i].type, type) == 0) {
            g_views[i].factory = factory;
            return true;
        }
    }
    if (g_nviews >= (int)CT_ARRAY_LEN(g_views))
        return false;
    snprintf(g_views[g_nviews].type, sizeof g_views[g_nviews].type, "%s", type);
    g_views[g_nviews].factory = factory;
    g_nviews++;
    return true;
}

void ct_views_init(void)
{
    if (g_views_ready)
        return;
    g_views_ready = true;
    ct_views_register("terminal", ct_view_terminal_new);
    ct_views_register("dummy", ct_view_dummy_new);
    ct_views_register("picture", ct_view_picture_new);
    ct_views_register("image", ct_view_picture_new);
    ct_views_register("browser", ct_view_browser_new);
    ct_views_register("cef", ct_view_cef_new);
    ct_views_register("greeting", ct_view_greeting_new);
}

CtPaneView *ct_view_create(const char *type, const char *arg, CtViewHost *host,
                           const CtConfig *cfg, char *err, size_t errsz)
{
    ct_views_init();
    if (!type || !*type)
        type = "terminal";
    for (int i = 0; i < g_nviews; i++) {
        if (strcmp(g_views[i].type, type) == 0)
            return g_views[i].factory(host, arg, cfg, err, errsz);
    }
    snprintf(err, errsz, "unknown pane provider '%s'", type);
    return NULL;
}

bool ct_view_parse_spec(const char *spec, char *type, size_t type_sz,
                        const char **arg)
{
    if (arg)
        *arg = NULL;
    if (!spec || !*spec) {
        snprintf(type, type_sz, "terminal");
        return true;
    }
    const char *colon = strchr(spec, ':');
    size_t n = colon ? (size_t)(colon - spec) : strlen(spec);
    if (n == 0 || n >= type_sz)
        return false;
    memcpy(type, spec, n);
    type[n] = '\0';
    if (arg && colon)
        *arg = colon + 1;
    return true;
}
