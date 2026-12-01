#ifndef CTERM_BROWSER_H
#define CTERM_BROWSER_H

#include "cterm/common.h"

#include <stdint.h>

typedef struct CtBrowser CtBrowser;

typedef struct {
    /* RGBA8888 frame owned by the browser; valid until the next callback. */
    void (*on_frame)(void *user, const uint8_t *rgba, int w, int h);
    void (*on_title)(void *user, const char *title);
    void (*on_address)(void *user, const char *url);
    void (*on_status)(void *user, const char *text);
    /* A user-gesture popup (target=_blank etc.) was canceled: the app should
     * open the URL itself, e.g. as a new pane next to the browser. */
    void (*on_popup)(void *user, const char *url);
} CtBrowserCallbacks;

CtBrowser *ct_browser_spawn(const char *url, const CtBrowserCallbacks *cb,
                            void *user, char *err, size_t errsz);
void ct_browser_destroy(CtBrowser *b);

int ct_browser_fd(const CtBrowser *b);
void ct_browser_pump(CtBrowser *b);
bool ct_browser_dead(CtBrowser *b);
bool ct_browser_ready(const CtBrowser *b);

void ct_browser_resize(CtBrowser *b, int w, int h);
void ct_browser_navigate(CtBrowser *b, const char *url);
/* cmd: "back", "forward", "reload" */
void ct_browser_command(CtBrowser *b, const char *cmd);

/* key/text input. Returns true when the key was consumed. */
bool ct_browser_key(CtBrowser *b, uint32_t keysym, uint8_t mods, bool pressed,
                    bool repeat);
void ct_browser_text(CtBrowser *b, const char *utf8);
void ct_browser_paste(CtBrowser *b, const char *utf8);

/* action: CT_MOUSE_PRESS/RELEASE/MOVE; x,y in view coordinates */
void ct_browser_mouse(CtBrowser *b, int action, int button, int x, int y,
                      uint8_t mods, int clicks);
void ct_browser_wheel(CtBrowser *b, int x, int y, float delta_x,
                      float delta_y);

#endif
