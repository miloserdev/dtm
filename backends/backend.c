#include "cterm/backend.h"

#include <strings.h>
#include <unistd.h>

CtBackend *ct_backend_sdl_new(void);
CtBackend *ct_backend_fbdev_new(void);

#ifdef CTERM_HAVE_DRM
CtBackend *ct_backend_drm_new(void);
#else
static CtBackend *ct_backend_drm_new(void)
{
    return NULL;
}
#endif

static bool has_graphics_env(void)
{
    const char *d = getenv("DISPLAY");
    const char *w = getenv("WAYLAND_DISPLAY");
    return (d && *d) || (w && *w);
}

static bool has_drm_device(void)
{
    for (int i = 0; i < 16; i++) {
        char path[64];
        snprintf(path, sizeof path, "/dev/dri/card%d", i);
        if (access(path, R_OK | W_OK) == 0)
            return true;
    }
    return false;
}

CtBackend *ct_backend_create(const CtConfig *cfg)
{
    const char *b = cfg->backend;
    if (strcasecmp(b, "fb") == 0 || strcasecmp(b, "fbdev") == 0)
        return ct_backend_fbdev_new();
    if (strcasecmp(b, "dri") == 0 || strcasecmp(b, "drm") == 0)
        return ct_backend_drm_new();
    if (strcasecmp(b, "sdl") == 0 || strcasecmp(b, "x11") == 0 ||
        strcasecmp(b, "wayland") == 0 || strcasecmp(b, "kmsdrm") == 0)
        return ct_backend_sdl_new();
    if (strcasecmp(b, "auto") == 0) {
        if (has_graphics_env())
            return ct_backend_sdl_new();
#ifdef CTERM_HAVE_DRM
        if (has_drm_device())
            return ct_backend_drm_new();
#endif
        return ct_backend_fbdev_new();
    }
    return NULL;
}

void ct_backend_destroy(CtBackend *be)
{
    if (!be)
        return;
    if (be->shutdown)
        be->shutdown(be);
    free(be);
}

#ifndef CTERM_HAVE_DRM
int ct_drm_list_displays(FILE *out)
{
    fprintf(out, "DRM backend is not available in this build\n");
    return 0;
}
#endif
