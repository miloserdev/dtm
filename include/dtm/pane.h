#ifndef DTM_PANE_H
#define DTM_PANE_H

#include "dtm/common.h"
#include "dtm/config.h"
#include "dtm/input.h"
#include "dtm/scene.h"

typedef struct DtmPaneView DtmPaneView;

typedef struct DtmViewHost {
    void *user;
    void (*redraw)(void *user);
    void (*activity)(void *user);
    void (*title)(void *user, const char *title);
    void (*bell)(void *user);
    bool (*clipboard_get)(void *user, char *buf, size_t cap);
    bool (*clipboard_set)(void *user, const char *text);
    /* Ask the app to open another view next to this one (popups, links). */
    void (*open_view)(void *user, const char *spec);
    /* Ask the app to replace this view with another spec (greeting). */
    void (*replace)(void *user, const char *spec);
} DtmViewHost;

typedef enum {
    DTM_MOUSE_PRESS = 0,
    DTM_MOUSE_RELEASE,
    DTM_MOUSE_MOVE,
} DtmMouseAction;

typedef struct DtmViewVtbl {
    const char *type;
    void (*destroy)(DtmPaneView *view);
    void (*layout)(DtmPaneView *view, DtmRect content, int cell_w, int cell_h);
    void (*render)(DtmPaneView *view, DtmScene *scene, const DtmConfig *cfg,
                   bool focused);
    bool (*key)(DtmPaneView *view, uint32_t keysym, uint8_t mods, bool pressed,
                bool repeat);
    void (*text)(DtmPaneView *view, const char *utf8);
    void (*paste)(DtmPaneView *view, const char *utf8);
    void (*mouse)(DtmPaneView *view, DtmMouseAction action, int button, int x,
                  int y, uint8_t mods, int clicks);
    void (*scroll)(DtmPaneView *view, int lines, int x, int y);
    void (*navigate)(DtmPaneView *view, const char *url);
    void (*command)(DtmPaneView *view, const char *cmd); /* back|forward|reload */
    bool (*cursor_info)(DtmPaneView *view, int *row, int *col, int *style,
                        bool *visible);
    char *(*selection)(DtmPaneView *view);
    const char *(*title)(DtmPaneView *view);
    int (*fd)(DtmPaneView *view);
    void (*pump)(DtmPaneView *view);
    void (*flush)(DtmPaneView *view);
    bool (*dead)(DtmPaneView *view);
    bool animated; /* needs continuous redraws */
} DtmViewVtbl;

struct DtmPaneView {
    const DtmViewVtbl *vt;
    void *impl;
    DtmViewHost *host;
};

typedef DtmPaneView *(*DtmViewFactory)(DtmViewHost *host, const char *arg,
                                     const DtmConfig *cfg, char *err,
                                     size_t errsz);

void dtm_views_init(void);
bool dtm_views_register(const char *type, DtmViewFactory factory);
DtmPaneView *dtm_view_create(const char *type, const char *arg, DtmViewHost *host,
                           const DtmConfig *cfg, char *err, size_t errsz);
bool dtm_view_parse_spec(const char *spec, char *type, size_t type_sz,
                        const char **arg);

#endif
