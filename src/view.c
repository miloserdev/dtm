#include "dtm/pane.h"

typedef struct {
    char type[24];
    DtmViewFactory factory;
} ViewEntry;

static ViewEntry g_views[32];
static int g_nviews;
static bool g_views_ready;

DtmPaneView *dtm_view_terminal_new(DtmViewHost *host, const char *arg,
                                 const DtmConfig *cfg, char *err, size_t errsz);
DtmPaneView *dtm_view_picture_new(DtmViewHost *host, const char *arg,
                                const DtmConfig *cfg, char *err, size_t errsz);
DtmPaneView *dtm_view_dummy_new(DtmViewHost *host, const char *arg,
                              const DtmConfig *cfg, char *err, size_t errsz);
DtmPaneView *dtm_view_browser_new(DtmViewHost *host, const char *arg,
                                const DtmConfig *cfg, char *err,
                                size_t errsz);
DtmPaneView *dtm_view_cef_new(DtmViewHost *host, const char *arg,
                            const DtmConfig *cfg, char *err, size_t errsz);
DtmPaneView *dtm_view_greeting_new(DtmViewHost *host, const char *arg,
                                 const DtmConfig *cfg, char *err, size_t errsz);

bool dtm_views_register(const char *type, DtmViewFactory factory)
{
    if (!type || !*type || !factory)
        return false;
    for (int i = 0; i < g_nviews; i++) {
        if (strcmp(g_views[i].type, type) == 0) {
            g_views[i].factory = factory;
            return true;
        }
    }
    if (g_nviews >= (int)DTM_ARRAY_LEN(g_views))
        return false;
    snprintf(g_views[g_nviews].type, sizeof g_views[g_nviews].type, "%s", type);
    g_views[g_nviews].factory = factory;
    g_nviews++;
    return true;
}

void dtm_views_init(void)
{
    if (g_views_ready)
        return;
    g_views_ready = true;
    dtm_views_register("terminal", dtm_view_terminal_new);
    dtm_views_register("dummy", dtm_view_dummy_new);
    dtm_views_register("picture", dtm_view_picture_new);
    dtm_views_register("image", dtm_view_picture_new);
    dtm_views_register("browser", dtm_view_browser_new);
    dtm_views_register("cef", dtm_view_cef_new);
    dtm_views_register("greeting", dtm_view_greeting_new);
}

DtmPaneView *dtm_view_create(const char *type, const char *arg, DtmViewHost *host,
                           const DtmConfig *cfg, char *err, size_t errsz)
{
    dtm_views_init();
    if (!type || !*type)
        type = "terminal";
    for (int i = 0; i < g_nviews; i++) {
        if (strcmp(g_views[i].type, type) == 0)
            return g_views[i].factory(host, arg, cfg, err, errsz);
    }
    snprintf(err, errsz, "unknown pane provider '%s'", type);
    return NULL;
}

bool dtm_view_parse_spec(const char *spec, char *type, size_t type_sz,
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
