#ifndef DTM_LINUX_INPUT_H
#define DTM_LINUX_INPUT_H

#include "dtm/input.h"

typedef struct DtmLinuxInput DtmLinuxInput;

DtmLinuxInput *dtm_linux_input_create(int width, int height,
                                    char *err, size_t errsz);
void dtm_linux_input_destroy(DtmLinuxInput *input);
void dtm_linux_input_set_size(DtmLinuxInput *input, int width, int height);
int dtm_linux_input_fd(const DtmLinuxInput *input);
int dtm_linux_input_device_count(const DtmLinuxInput *input);
void dtm_linux_input_wait(DtmLinuxInput *input, int timeout_ms);
int dtm_linux_input_poll(DtmLinuxInput *input, DtmInputEvent *out, int max);
bool dtm_linux_input_pointer(const DtmLinuxInput *input, int *x, int *y);

/* Multiplexing helpers: backends that poll several fds (e.g. DRM page flip
 * events) use these to keep keyboard/mouse responsive. */
void dtm_linux_input_tick(DtmLinuxInput *input);              /* due repeats */
int dtm_linux_input_timeout(DtmLinuxInput *input, int timeout_ms);
void dtm_linux_input_dispatch(DtmLinuxInput *input);          /* if readable */

/* Put the controlling VT into KD_GRAPHICS while a KMS/fb backend owns the
 * screen, and restore the previous mode afterwards. Returns -1 if the tty is
 * not available. */
int dtm_linux_console_graphics_enter(void);
void dtm_linux_console_graphics_leave(int fd);

#endif
