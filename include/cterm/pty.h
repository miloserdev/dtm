#ifndef CTERM_PTY_H
#define CTERM_PTY_H

#include "cterm/common.h"
#include <sys/types.h>

typedef struct {
    int master;
    pid_t pid;
    bool eof;
    char *wbuf;
    size_t wlen, wcap;
} CtPty;

CtPty *ct_pty_spawn(const char *shell, const char *term, int rows, int cols,
                    int xpixel, int ypixel, char *err, size_t errsz);
void ct_pty_close(CtPty *pty);

/* >0 bytes, 0 EOF, -1 error/EOF, -2 would block. */
ssize_t ct_pty_read(CtPty *pty, void *buf, size_t n);
ssize_t ct_pty_write(CtPty *pty, const void *buf, size_t n);
void ct_pty_flush(CtPty *pty);
void ct_pty_resize(CtPty *pty, int rows, int cols, int xpixel, int ypixel);
int ct_pty_fd(const CtPty *pty);
bool ct_pty_eof(const CtPty *pty);

#endif
