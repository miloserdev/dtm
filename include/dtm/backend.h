#ifndef DTM_BACKEND_H
#define DTM_BACKEND_H

#include "dtm/common.h"
#include "dtm/config.h"
#include "dtm/input.h"
#include "dtm/scene.h"
#include "dtm/font.h"

typedef struct DtmBackend DtmBackend;

typedef enum {
    DTM_CURSOR_DEFAULT = 0,
    DTM_CURSOR_MOVE,
    DTM_CURSOR_EW,
    DTM_CURSOR_NS,
    DTM_CURSOR_HAND,
    DTM_CURSOR_COUNT
} DtmCursorKind;

struct DtmBackend {
    const char *name;
    DtmFont *font;          /* borrowed, shared with the application */
    float scale;           /* pixel scale of the window */
    float present_interval; /* ambient animation frame interval in seconds */
    float min_interval;     /* minimum spacing between dirty frames */
    bool own_input;         /* backend consumes input directly (no WM) */

    bool (*init)(DtmBackend *be, const DtmConfig *cfg, char *err, size_t errsz);
    void (*shutdown)(DtmBackend *be);
    void (*wait)(DtmBackend *be, int timeout_ms);
    int (*poll_input)(DtmBackend *be, DtmInputEvent *out, int max);
    bool (*take_resize)(DtmBackend *be, int *w, int *h);
    void (*present)(DtmBackend *be, const DtmScene *scene);
    void (*set_title)(DtmBackend *be, const char *title);
    void (*set_opacity)(DtmBackend *be, float opacity);
    void (*bell)(DtmBackend *be);
    bool (*clipboard_get)(DtmBackend *be, char *buf, size_t cap);
    bool (*clipboard_set)(DtmBackend *be, const char *text);
    void (*set_cursor)(DtmBackend *be, DtmCursorKind kind);
    void (*capture_mouse)(DtmBackend *be, bool enabled);
    void (*font_changed)(DtmBackend *be);
    void (*set_blur)(DtmBackend *be, bool enabled);

    void *impl;
};

DtmBackend *dtm_backend_create(const DtmConfig *cfg);
void dtm_backend_destroy(DtmBackend *be);

/* Enumerate DRM connectors and modes (for --list-displays). */
int dtm_drm_list_displays(FILE *out);

#endif
