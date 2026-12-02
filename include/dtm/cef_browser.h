#ifndef DTM_CEF_BROWSER_H
#define DTM_CEF_BROWSER_H

#include "dtm/browser.h"
#include "dtm/config.h"
#include "dtm/common.h"

typedef struct DtmCefBrowser DtmCefBrowser;

/* Process-wide. dtm_cef_subprocess() must run first in main(); it returns
 * the subprocess exit code or -1 when this is the main process. */
int dtm_cef_subprocess(int argc, char **argv);
void dtm_cef_set_config(const DtmConfig *cfg);
bool dtm_cef_init(char *err, size_t errsz);
void dtm_cef_shutdown(void);
void dtm_cef_pump(void);

DtmCefBrowser *dtm_cef_spawn(const char *url, const DtmBrowserCallbacks *cb,
                           void *user, char *err, size_t errsz);
void dtm_cef_destroy(DtmCefBrowser *b);
void dtm_cef_resize(DtmCefBrowser *b, int w, int h);
void dtm_cef_navigate(DtmCefBrowser *b, const char *url);
void dtm_cef_command(DtmCefBrowser *b, const char *cmd); /* back|forward|reload */
bool dtm_cef_key(DtmCefBrowser *b, uint32_t keysym, uint8_t mods, bool pressed,
                bool repeat);
void dtm_cef_text(DtmCefBrowser *b, const char *utf8);
void dtm_cef_paste(DtmCefBrowser *b, const char *utf8);
void dtm_cef_mouse(DtmCefBrowser *b, int action, int button, int x, int y,
                  uint8_t mods, int clicks);
void dtm_cef_wheel(DtmCefBrowser *b, int x, int y, float delta_x, float delta_y);

#endif
