#ifndef CTERM_CEF_BROWSER_H
#define CTERM_CEF_BROWSER_H

#include "cterm/browser.h"
#include "cterm/config.h"
#include "cterm/common.h"

typedef struct CtCefBrowser CtCefBrowser;

/* Process-wide. ct_cef_subprocess() must run first in main(); it returns
 * the subprocess exit code or -1 when this is the main process. */
int ct_cef_subprocess(int argc, char **argv);
void ct_cef_set_config(const CtConfig *cfg);
bool ct_cef_init(char *err, size_t errsz);
void ct_cef_shutdown(void);
void ct_cef_pump(void);

CtCefBrowser *ct_cef_spawn(const char *url, const CtBrowserCallbacks *cb,
                           void *user, char *err, size_t errsz);
void ct_cef_destroy(CtCefBrowser *b);
void ct_cef_resize(CtCefBrowser *b, int w, int h);
void ct_cef_navigate(CtCefBrowser *b, const char *url);
void ct_cef_command(CtCefBrowser *b, const char *cmd); /* back|forward|reload */
bool ct_cef_key(CtCefBrowser *b, uint32_t keysym, uint8_t mods, bool pressed,
                bool repeat);
void ct_cef_text(CtCefBrowser *b, const char *utf8);
void ct_cef_paste(CtCefBrowser *b, const char *utf8);
void ct_cef_mouse(CtCefBrowser *b, int action, int button, int x, int y,
                  uint8_t mods, int clicks);
void ct_cef_wheel(CtCefBrowser *b, int x, int y, float delta_x, float delta_y);

#endif
