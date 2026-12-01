#ifndef CTERM_LINUX_INPUT_H
#define CTERM_LINUX_INPUT_H

#include "cterm/input.h"

typedef struct CtLinuxInput CtLinuxInput;

CtLinuxInput *ct_linux_input_create(int width, int height,
                                    char *err, size_t errsz);
void ct_linux_input_destroy(CtLinuxInput *input);
void ct_linux_input_set_size(CtLinuxInput *input, int width, int height);
int ct_linux_input_fd(const CtLinuxInput *input);
int ct_linux_input_device_count(const CtLinuxInput *input);
void ct_linux_input_wait(CtLinuxInput *input, int timeout_ms);
int ct_linux_input_poll(CtLinuxInput *input, CtInputEvent *out, int max);
bool ct_linux_input_pointer(const CtLinuxInput *input, int *x, int *y);

/* Put the controlling VT into KD_GRAPHICS while a KMS/fb backend owns the
 * screen, and restore the previous mode afterwards. Returns -1 if the tty is
 * not available. */
int ct_linux_console_graphics_enter(void);
void ct_linux_console_graphics_leave(int fd);

#endif
