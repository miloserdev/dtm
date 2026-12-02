#ifndef CTERM_PANE_H
#define CTERM_PANE_H

#include "cterm/common.h"
#include "cterm/config.h"
#include "cterm/input.h"
#include "cterm/scene.h"

typedef struct CtPaneView CtPaneView;

typedef struct CtViewHost {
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
} CtViewHost;

typedef enum {
    CT_MOUSE_PRESS = 0,
    CT_MOUSE_RELEASE,
    CT_MOUSE_MOVE,
} CtMouseAction;

typedef struct CtViewVtbl {
    const char *type;
    void (*destroy)(CtPaneView *view);
    void (*layout)(CtPaneView *view, CtRect content, int cell_w, int cell_h);
    void (*render)(CtPaneView *view, CtScene *scene, const CtConfig *cfg,
                   bool focused);
    bool (*key)(CtPaneView *view, uint32_t keysym, uint8_t mods, bool pressed,
                bool repeat);
    void (*text)(CtPaneView *view, const char *utf8);
    void (*paste)(CtPaneView *view, const char *utf8);
    void (*mouse)(CtPaneView *view, CtMouseAction action, int button, int x,
                  int y, uint8_t mods, int clicks);
    void (*scroll)(CtPaneView *view, int lines, int x, int y);
    void (*navigate)(CtPaneView *view, const char *url);
    void (*command)(CtPaneView *view, const char *cmd); /* back|forward|reload */
    bool (*cursor_info)(CtPaneView *view, int *row, int *col, int *style,
                        bool *visible);
    char *(*selection)(CtPaneView *view);
    const char *(*title)(CtPaneView *view);
    int (*fd)(CtPaneView *view);
    void (*pump)(CtPaneView *view);
    void (*flush)(CtPaneView *view);
    bool (*dead)(CtPaneView *view);
    bool animated; /* needs continuous redraws */
} CtViewVtbl;

struct CtPaneView {
    const CtViewVtbl *vt;
    void *impl;
    CtViewHost *host;
};

typedef CtPaneView *(*CtViewFactory)(CtViewHost *host, const char *arg,
                                     const CtConfig *cfg, char *err,
                                     size_t errsz);

void ct_views_init(void);
bool ct_views_register(const char *type, CtViewFactory factory);
CtPaneView *ct_view_create(const char *type, const char *arg, CtViewHost *host,
                           const CtConfig *cfg, char *err, size_t errsz);
bool ct_view_parse_spec(const char *spec, char *type, size_t type_sz,
                        const char **arg);

#endif
