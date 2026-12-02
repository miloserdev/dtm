#ifndef DTM_PTY_H
#define DTM_PTY_H

#include "dtm/common.h"
#include <sys/types.h>

typedef struct {
    int master;
    pid_t pid;
    bool eof;
    char *wbuf;
    size_t wlen, wcap;
} DtmPty;

DtmPty *dtm_pty_spawn(const char *shell, const char *term, int rows, int cols,
                    int xpixel, int ypixel, char *err, size_t errsz);
void dtm_pty_close(DtmPty *pty);

/* >0 bytes, 0 EOF, -1 error/EOF, -2 would block. */
ssize_t dtm_pty_read(DtmPty *pty, void *buf, size_t n);
ssize_t dtm_pty_write(DtmPty *pty, const void *buf, size_t n);
void dtm_pty_flush(DtmPty *pty);
void dtm_pty_resize(DtmPty *pty, int rows, int cols, int xpixel, int ypixel);
int dtm_pty_fd(const DtmPty *pty);
bool dtm_pty_eof(const DtmPty *pty);

#endif
