#ifndef DTM_BROWSER_H
#define DTM_BROWSER_H

#include "dtm/common.h"

#include <stdint.h>

typedef struct DtmBrowser DtmBrowser;

typedef struct {
    /* RGBA8888 frame owned by the browser; valid until the next callback. */
    void (*on_frame)(void *user, const uint8_t *rgba, int w, int h);
    void (*on_title)(void *user, const char *title);
    void (*on_address)(void *user, const char *url);
    void (*on_status)(void *user, const char *text);
    /* A user-gesture popup (target=_blank etc.) was canceled: the app should
     * open the URL itself, e.g. as a new pane next to the browser. */
    void (*on_popup)(void *user, const char *url);
} DtmBrowserCallbacks;

DtmBrowser *dtm_browser_spawn(const char *url, const DtmBrowserCallbacks *cb,
                            void *user, char *err, size_t errsz);
void dtm_browser_destroy(DtmBrowser *b);

int dtm_browser_fd(const DtmBrowser *b);
void dtm_browser_pump(DtmBrowser *b);
bool dtm_browser_dead(DtmBrowser *b);
bool dtm_browser_ready(const DtmBrowser *b);

void dtm_browser_resize(DtmBrowser *b, int w, int h);
void dtm_browser_navigate(DtmBrowser *b, const char *url);
/* cmd: "back", "forward", "reload" */
void dtm_browser_command(DtmBrowser *b, const char *cmd);

/* key/text input. Returns true when the key was consumed. */
bool dtm_browser_key(DtmBrowser *b, uint32_t keysym, uint8_t mods, bool pressed,
                    bool repeat);
void dtm_browser_text(DtmBrowser *b, const char *utf8);
void dtm_browser_paste(DtmBrowser *b, const char *utf8);

/* action: DTM_MOUSE_PRESS/RELEASE/MOVE; x,y in view coordinates */
void dtm_browser_mouse(DtmBrowser *b, int action, int button, int x, int y,
                      uint8_t mods, int clicks);
void dtm_browser_wheel(DtmBrowser *b, int x, int y, float delta_x,
                      float delta_y);

#endif
