#ifndef CTERM_BACKEND_H
#define CTERM_BACKEND_H

#include "cterm/common.h"
#include "cterm/config.h"
#include "cterm/input.h"
#include "cterm/scene.h"
#include "cterm/font.h"

typedef struct CtBackend CtBackend;

typedef enum {
    CT_CURSOR_DEFAULT = 0,
    CT_CURSOR_MOVE,
    CT_CURSOR_EW,
    CT_CURSOR_NS,
    CT_CURSOR_HAND,
    CT_CURSOR_COUNT
} CtCursorKind;

struct CtBackend {
    const char *name;
    CtFont *font;          /* borrowed, shared with the application */
    float scale;           /* pixel scale of the window */
    float present_interval; /* ambient animation frame interval in seconds */
    float min_interval;     /* minimum spacing between dirty frames */
    bool own_input;         /* backend consumes input directly (no WM) */

    bool (*init)(CtBackend *be, const CtConfig *cfg, char *err, size_t errsz);
    void (*shutdown)(CtBackend *be);
    void (*wait)(CtBackend *be, int timeout_ms);
    int (*poll_input)(CtBackend *be, CtInputEvent *out, int max);
    bool (*take_resize)(CtBackend *be, int *w, int *h);
    void (*present)(CtBackend *be, const CtScene *scene);
    void (*set_title)(CtBackend *be, const char *title);
    void (*set_opacity)(CtBackend *be, float opacity);
    void (*bell)(CtBackend *be);
    bool (*clipboard_get)(CtBackend *be, char *buf, size_t cap);
    bool (*clipboard_set)(CtBackend *be, const char *text);
    void (*set_cursor)(CtBackend *be, CtCursorKind kind);
    void (*capture_mouse)(CtBackend *be, bool enabled);
    void (*font_changed)(CtBackend *be);
    void (*set_blur)(CtBackend *be, bool enabled);

    void *impl;
};

CtBackend *ct_backend_create(const CtConfig *cfg);
void ct_backend_destroy(CtBackend *be);

/* Enumerate DRM connectors and modes (for --list-displays). */
int ct_drm_list_displays(FILE *out);

#endif
