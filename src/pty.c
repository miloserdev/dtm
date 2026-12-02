#include "dtm/pty.h"

#include <errno.h>
#include <fcntl.h>
#include <pty.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>

#define PTY_WBUF_MAX (1u << 20)

DtmPty *dtm_pty_spawn(const char *shell, const char *term, int rows, int cols,
                    int xpixel, int ypixel, char *err, size_t errsz)
{
    struct winsize ws = {0};
    ws.ws_row = (unsigned short)rows;
    ws.ws_col = (unsigned short)cols;
    ws.ws_xpixel = (unsigned short)xpixel;
    ws.ws_ypixel = (unsigned short)ypixel;

    int master = -1;
    pid_t pid = forkpty(&master, NULL, NULL, &ws);
    if (pid < 0) {
        snprintf(err, errsz, "forkpty failed: %s", strerror(errno));
        return NULL;
    }

    if (pid == 0) {
        signal(SIGCHLD, SIG_DFL);
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        signal(SIGHUP, SIG_DFL);
        signal(SIGPIPE, SIG_DFL);
        setenv("TERM", term && *term ? term : "xterm-256color", 1);
        setenv("COLORTERM", "truecolor", 1);
        setenv("TERM_PROGRAM", "dtm", 1);
        setenv("TERM_PROGRAM_VERSION", "0.1.0", 1);
        unsetenv("LINES");
        unsetenv("COLUMNS");

        const char *sh = shell && *shell ? shell : getenv("SHELL");
        if (!sh || !*sh)
            sh = "/bin/sh";
        execl(sh, sh, (char *)NULL);
        _exit(127);
    }

    int flags = fcntl(master, F_GETFL, 0);
    if (flags >= 0)
        fcntl(master, F_SETFL, flags | O_NONBLOCK);
    fcntl(master, F_SETFD, FD_CLOEXEC);

    DtmPty *pty = calloc(1, sizeof *pty);
    if (!pty) {
        close(master);
        kill(pid, SIGHUP);
        snprintf(err, errsz, "out of memory");
        return NULL;
    }
    pty->master = master;
    pty->pid = pid;
    return pty;
}

void dtm_pty_close(DtmPty *pty)
{
    if (!pty)
        return;
    if (pty->master >= 0)
        close(pty->master);
    pty->master = -1;
    if (pty->pid > 0) {
        kill(pty->pid, SIGHUP);
        waitpid(pty->pid, NULL, WNOHANG);
        pty->pid = -1;
    }
    free(pty->wbuf);
    free(pty);
}

ssize_t dtm_pty_read(DtmPty *pty, void *buf, size_t n)
{
    if (!pty || pty->master < 0)
        return 0;
    for (;;) {
        ssize_t r = read(pty->master, buf, n);
        if (r > 0)
            return r;
        if (r == 0) {
            pty->eof = true;
            return 0;
        }
        if (errno == EINTR)
            continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK)
            return -2;
        pty->eof = true;
        return -1;
    }
}

void dtm_pty_flush(DtmPty *pty)
{
    if (!pty || pty->master < 0)
        return;
    size_t off = 0;
    while (off < pty->wlen) {
        ssize_t w = write(pty->master, pty->wbuf + off, pty->wlen - off);
        if (w > 0) {
            off += (size_t)w;
            continue;
        }
        if (w < 0 && (errno == EINTR))
            continue;
        if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
            break;
        pty->eof = true;
        pty->wlen = 0;
        return;
    }
    if (off > 0) {
        memmove(pty->wbuf, pty->wbuf + off, pty->wlen - off);
        pty->wlen -= off;
    }
}

ssize_t dtm_pty_write(DtmPty *pty, const void *buf, size_t n)
{
    if (!pty || n == 0)
        return 0;
    if (pty->master < 0 || pty->eof)
        return -1;

    dtm_pty_flush(pty);
    size_t space = PTY_WBUF_MAX - pty->wlen;
    if (space == 0)
        return 0;
    size_t want = n < space ? n : space;
    if (pty->wlen + want > pty->wcap) {
        size_t cap = pty->wcap ? pty->wcap : 4096;
        while (cap < pty->wlen + want)
            cap *= 2;
        char *nb = realloc(pty->wbuf, cap);
        if (!nb)
            return -1;
        pty->wbuf = nb;
        pty->wcap = cap;
    }
    memcpy(pty->wbuf + pty->wlen, buf, want);
    pty->wlen += want;
    dtm_pty_flush(pty);
    return (ssize_t)want;
}

void dtm_pty_resize(DtmPty *pty, int rows, int cols, int xpixel, int ypixel)
{
    if (!pty || pty->master < 0)
        return;
    struct winsize ws = {0};
    ws.ws_row = (unsigned short)rows;
    ws.ws_col = (unsigned short)cols;
    ws.ws_xpixel = (unsigned short)xpixel;
    ws.ws_ypixel = (unsigned short)ypixel;
    ioctl(pty->master, TIOCSWINSZ, &ws);
}

int dtm_pty_fd(const DtmPty *pty)
{
    return pty ? pty->master : -1;
}

bool dtm_pty_eof(const DtmPty *pty)
{
    return !pty || pty->eof;
}
