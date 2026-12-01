#include "cterm/browser.h"

#include "cterm/pane.h"

#include <cjson/cJSON.h>
#include <jpeglib.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <setjmp.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/timerfd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define WS_RBUF_MAX (64u << 20)
#define WS_SBUF_CAP 65536
#define START_TIMEOUT_MS 15000
#define TITLE_POLL_MS 500

enum {
    ST_PORT = 0, /* waiting for DevToolsActivePort */
    ST_TCP,      /* connect() in progress */
    ST_OPEN,     /* websocket handshake sent, waiting for 101 */
    ST_TARGET,   /* Target.createTarget sent */
    ST_ATTACH,   /* Target.attachToTarget sent */
    ST_RUN,      /* session attached, screencast running */
};

struct CtBrowser {
    CtBrowserCallbacks cb;
    void *user;

    pid_t pid;
    int state;
    uint64_t start_ms;
    uint64_t last_title_ms;

    char profile_dir[512];
    char port_file[600];
    char browser_bin[256];
    char ws_path[256];
    int port;

    int tcp_fd;
    int timer_fd;

    char *rbuf;
    size_t rlen, rcap;
    char *frag;
    size_t flen, fcap;
    char sbuf[WS_SBUF_CAP];
    size_t slen;

    int next_id;
    int create_id, attach_id, eval_id;
    char session_id[64];

    int vw, vh;
    char start_url[512];
    char title[256];
    bool dead;
    int err_fd;
    int err_lines;
    char errmsg[320];
    int attempts;
    int exit_code;
};

/* ---------------------------------------------------------------- helpers */

static int cdp_mods(uint8_t mods)
{
    int m = 0;
    if (mods & CT_MOD_ALT) m |= 1;
    if (mods & CT_MOD_CTRL) m |= 2;
    if (mods & CT_MOD_SUPER) m |= 4;
    if (mods & CT_MOD_SHIFT) m |= 8;
    return m;
}

static int b64_val(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

static uint8_t *b64_decode(const char *s, size_t len, size_t *out_len)
{
    while (len > 0 && (s[len - 1] == '=' || s[len - 1] == '\n' ||
                       s[len - 1] == '\r'))
        len--;
    if (len % 4 != 0)
        return NULL;
    size_t n = len / 4 * 3;
    uint8_t *out = malloc(n + 1);
    if (!out)
        return NULL;
    size_t o = 0;
    for (size_t i = 0; i < len; i += 4) {
        int a = b64_val(s[i]), b = b64_val(s[i + 1]);
        int c = b64_val(s[i + 2]), d = b64_val(s[i + 3]);
        if (a < 0 || b < 0 || c < 0 || d < 0) {
            free(out);
            return NULL;
        }
        out[o++] = (uint8_t)((a << 2) | (b >> 4));
        if (s[i + 2] != '=')
            out[o++] = (uint8_t)((b << 4) | (c >> 2));
        if (s[i + 3] != '=')
            out[o++] = (uint8_t)((c << 6) | d);
    }
    *out_len = o;
    return out;
}

struct bv_jpeg_err {
    struct jpeg_error_mgr pub;
    jmp_buf setjmp_buffer;
};

static void bv_jpeg_error_exit(j_common_ptr cinfo)
{
    struct bv_jpeg_err *err = (struct bv_jpeg_err *)cinfo->err;
    (*cinfo->err->output_message)(cinfo);
    longjmp(err->setjmp_buffer, 1);
}

static bool jpeg_to_rgba(const uint8_t *data, size_t len, uint8_t **out,
                         int *w, int *h)
{
    struct jpeg_decompress_struct cinfo;
    struct bv_jpeg_err jerr;
    memset(&cinfo, 0, sizeof cinfo);
    cinfo.err = jpeg_std_error(&jerr.pub);
    jerr.pub.error_exit = bv_jpeg_error_exit;
    jpeg_create_decompress(&cinfo);
    if (setjmp(jerr.setjmp_buffer)) {
        jpeg_destroy_decompress(&cinfo);
        return false;
    }
    jpeg_mem_src(&cinfo, data, (unsigned long)len);
    if (jpeg_read_header(&cinfo, TRUE) != JPEG_HEADER_OK) {
        jpeg_destroy_decompress(&cinfo);
        return false;
    }
    cinfo.out_color_space = JCS_RGB;
    jpeg_start_decompress(&cinfo);

    int width = (int)cinfo.output_width;
    int height = (int)cinfo.output_height;
    if (width <= 0 || height <= 0 || width > 8192 || height > 8192) {
        jpeg_destroy_decompress(&cinfo);
        return false;
    }
    uint8_t *rgba = malloc((size_t)width * (size_t)height * 4);
    uint8_t *row = malloc((size_t)width * 3);
    if (!rgba || !row) {
        free(rgba);
        free(row);
        jpeg_destroy_decompress(&cinfo);
        return false;
    }
    while (cinfo.output_scanline < (unsigned)height) {
        JSAMPROW rp = row;
        jpeg_read_scanlines(&cinfo, &rp, 1);
        uint8_t *dst = rgba + (size_t)(cinfo.output_scanline - 1) *
                                  (size_t)width * 4;
        for (int x = 0; x < width; x++) {
            dst[x * 4 + 0] = row[x * 3 + 0];
            dst[x * 4 + 1] = row[x * 3 + 1];
            dst[x * 4 + 2] = row[x * 3 + 2];
            dst[x * 4 + 3] = 255;
        }
    }
    free(row);
    jpeg_finish_decompress(&cinfo);
    jpeg_destroy_decompress(&cinfo);
    *out = rgba;
    *w = width;
    *h = height;
    return true;
}

/* ----------------------------------------------------------- websocket io */

static void flush_send(CtBrowser *b);

static void ws_send_raw(CtBrowser *b, const void *data, size_t n)
{
    if (b->slen + n > sizeof b->sbuf)
        return;
    memcpy(b->sbuf + b->slen, data, n);
    b->slen += n;
    if (b->tcp_fd >= 0)
        flush_send(b);
}

static void ws_send(CtBrowser *b, const char *text)
{
    size_t n = strlen(text);
    unsigned char hdr[14];
    size_t hl = 0;
    hdr[0] = 0x81; /* FIN | text */
    if (n < 126) {
        hdr[1] = (unsigned char)(0x80 | n);
        hl = 2;
    } else if (n < 65536) {
        hdr[1] = 0x80 | 126;
        hdr[2] = (unsigned char)(n >> 8);
        hdr[3] = (unsigned char)n;
        hl = 4;
    } else {
        hdr[1] = 0x80 | 127;
        uint64_t v = (uint64_t)n;
        for (int i = 0; i < 8; i++)
            hdr[9 - i] = (unsigned char)(v >> (8 * i));
        hl = 10;
    }
    unsigned char mask[4] = {(unsigned char)b->next_id,
                             (unsigned char)(b->next_id >> 8), 0x3d, 0x7a};
    memcpy(hdr + hl, mask, 4);
    hl += 4;
    ws_send_raw(b, hdr, hl);
    if (b->slen + n > sizeof b->sbuf)
        return;
    char *dst = b->sbuf + b->slen;
    for (size_t i = 0; i < n; i++)
        dst[i] = text[i] ^ (char)mask[i % 4];
    b->slen += n;
    if (b->tcp_fd >= 0)
        flush_send(b);
}

static void ws_send_pong(CtBrowser *b, const uint8_t *payload, size_t n)
{
    unsigned char hdr[14];
    size_t hl = 0;
    hdr[0] = 0x8A; /* FIN | pong */
    if (n < 126) {
        hdr[1] = (unsigned char)(0x80 | n);
        hl = 2;
    } else {
        hdr[1] = 0x80 | 126;
        hdr[2] = (unsigned char)(n >> 8);
        hdr[3] = (unsigned char)n;
        hl = 4;
    }
    unsigned char mask[4] = {0x12, 0x34, 0x56, 0x78};
    memcpy(hdr + hl, mask, 4);
    hl += 4;
    ws_send_raw(b, hdr, hl);
    if (b->slen + n > sizeof b->sbuf)
        return;
    char *dst = b->sbuf + b->slen;
    for (size_t i = 0; i < n; i++)
        dst[i] = (char)(payload[i] ^ mask[i % 4]);
    b->slen += n;
}

static void send_cmd(CtBrowser *b, int id, const char *method, cJSON *params)
{
    cJSON *m = cJSON_CreateObject();
    if (!m) {
        cJSON_Delete(params);
        return;
    }
    cJSON_AddNumberToObject(m, "id", id);
    cJSON_AddStringToObject(m, "method", method);
    if (b->session_id[0])
        cJSON_AddStringToObject(m, "sessionId", b->session_id);
    if (params)
        cJSON_AddItemToObject(m, "params", params);
    char *txt = cJSON_PrintUnformatted(m);
    if (txt) {
        ws_send(b, txt);
        cJSON_free(txt);
    }
    cJSON_Delete(m);
}

/* ------------------------------------------------------------- key mapping */

typedef struct {
    uint32_t sym;
    const char *key;
    const char *code;
    int vk;
} KeyMap;

static const KeyMap k_keymap[] = {
    {XKB_KEY_Return, "Enter", "Enter", 13},
    {XKB_KEY_KP_Enter, "Enter", "NumpadEnter", 13},
    {XKB_KEY_Escape, "Escape", "Escape", 27},
    {XKB_KEY_BackSpace, "Backspace", "Backspace", 8},
    {XKB_KEY_Tab, "Tab", "Tab", 9},
    {XKB_KEY_space, " ", "Space", 32},
    {XKB_KEY_Left, "ArrowLeft", "ArrowLeft", 37},
    {XKB_KEY_Right, "ArrowRight", "ArrowRight", 39},
    {XKB_KEY_Up, "ArrowUp", "ArrowUp", 38},
    {XKB_KEY_Down, "ArrowDown", "ArrowDown", 40},
    {XKB_KEY_Home, "Home", "Home", 36},
    {XKB_KEY_End, "End", "End", 35},
    {XKB_KEY_Prior, "PageUp", "PageUp", 33},
    {XKB_KEY_Next, "PageDown", "PageDown", 34},
    {XKB_KEY_Insert, "Insert", "Insert", 45},
    {XKB_KEY_Delete, "Delete", "Delete", 46},
    {XKB_KEY_F1, "F1", "F1", 112},
    {XKB_KEY_F2, "F2", "F2", 113},
    {XKB_KEY_F3, "F3", "F3", 114},
    {XKB_KEY_F4, "F4", "F4", 115},
    {XKB_KEY_F5, "F5", "F5", 116},
    {XKB_KEY_F6, "F6", "F6", 117},
    {XKB_KEY_F7, "F7", "F7", 118},
    {XKB_KEY_F8, "F8", "F8", 119},
    {XKB_KEY_F9, "F9", "F9", 120},
    {XKB_KEY_F10, "F10", "F10", 121},
    {XKB_KEY_F11, "F11", "F11", 122},
    {XKB_KEY_F12, "F12", "F12", 123},
};

static const char *punct_code(uint32_t sym)
{
    switch (sym) {
    case '!': return "Digit1";
    case '@': return "Digit2";
    case '#': return "Digit3";
    case '$': return "Digit4";
    case '%': return "Digit5";
    case '^': return "Digit6";
    case '&': return "Digit7";
    case '*': return "Digit8";
    case '(': return "Digit9";
    case ')': return "Digit0";
    case '-': case '_': return "Minus";
    case '=': case '+': return "Equal";
    case '[': case '{': return "BracketLeft";
    case ']': case '}': return "BracketRight";
    case '\\': case '|': return "Backslash";
    case ';': case ':': return "Semicolon";
    case '\'': case '"': return "Quote";
    case '`': case '~': return "Backquote";
    case ',': case '<': return "Comma";
    case '.': case '>': return "Period";
    case '/': case '?': return "Slash";
    default: return NULL;
    }
}

static void key_for_sym(uint32_t sym, char *key, size_t key_sz, char *code,
                        size_t code_sz, int *vk)
{
    key[0] = '\0';
    code[0] = '\0';
    *vk = 0;
    for (size_t i = 0; i < sizeof k_keymap / sizeof k_keymap[0]; i++) {
        if (k_keymap[i].sym == sym) {
            snprintf(key, key_sz, "%s", k_keymap[i].key);
            snprintf(code, code_sz, "%s", k_keymap[i].code);
            *vk = k_keymap[i].vk;
            return;
        }
    }
    if (sym >= 'a' && sym <= 'z') {
        snprintf(key, key_sz, "%c", (char)sym);
        snprintf(code, code_sz, "Key%c", (char)(sym - 'a' + 'A'));
        *vk = (int)sym;
    } else if (sym >= 'A' && sym <= 'Z') {
        snprintf(key, key_sz, "%c", (char)sym);
        snprintf(code, code_sz, "Key%c", (char)sym);
        *vk = (int)sym;
    } else if (sym >= '0' && sym <= '9') {
        snprintf(key, key_sz, "%c", (char)sym);
        snprintf(code, code_sz, "Digit%c", (char)sym);
        *vk = (int)sym;
    } else if (sym >= 0x20 && sym <= 0x7e) {
        snprintf(key, key_sz, "%c", (char)sym);
        const char *pc = punct_code(sym);
        if (pc)
            snprintf(code, code_sz, "%s", pc);
        *vk = (int)sym;
    } else if (sym >= 0xa0) {
        uint8_t utf[8];
        int n = 0;
        if (sym < 0x800) {
            utf[n++] = (uint8_t)(0xC0 | (sym >> 6));
            utf[n++] = (uint8_t)(0x80 | (sym & 0x3F));
        } else if (sym < 0x10000) {
            utf[n++] = (uint8_t)(0xE0 | (sym >> 12));
            utf[n++] = (uint8_t)(0x80 | ((sym >> 6) & 0x3F));
            utf[n++] = (uint8_t)(0x80 | (sym & 0x3F));
        } else {
            utf[n++] = (uint8_t)(0xF0 | (sym >> 18));
            utf[n++] = (uint8_t)(0x80 | ((sym >> 12) & 0x3F));
            utf[n++] = (uint8_t)(0x80 | ((sym >> 6) & 0x3F));
            utf[n++] = (uint8_t)(0x80 | (sym & 0x3F));
        }
        utf[n] = '\0';
        snprintf(key, key_sz, "%s", (const char *)utf);
    }
}

/* -------------------------------------------------------------- messaging */

static void start_screencast(CtBrowser *b)
{
    cJSON *p = cJSON_CreateObject();
    cJSON_AddNumberToObject(p, "width", b->vw);
    cJSON_AddNumberToObject(p, "height", b->vh);
    cJSON_AddNumberToObject(p, "deviceScaleFactor", 1);
    cJSON_AddBoolToObject(p, "mobile", false);
    send_cmd(b, ++b->next_id, "Emulation.setDeviceMetricsOverride", p);

    cJSON *q = cJSON_CreateObject();
    cJSON_AddStringToObject(q, "format", "jpeg");
    cJSON_AddNumberToObject(q, "quality", 75);
    cJSON_AddNumberToObject(q, "maxWidth", b->vw);
    cJSON_AddNumberToObject(q, "maxHeight", b->vh);
    cJSON_AddNumberToObject(q, "everyNthFrame", 1);
    send_cmd(b, ++b->next_id, "Page.startScreencast", q);
}

static void start_session(CtBrowser *b)
{
    send_cmd(b, ++b->next_id, "Page.enable", cJSON_CreateObject());
    send_cmd(b, ++b->next_id, "Runtime.enable", cJSON_CreateObject());
    start_screencast(b);
    if (b->start_url[0]) {
        cJSON *p = cJSON_CreateObject();
        cJSON_AddStringToObject(p, "url", b->start_url);
        send_cmd(b, ++b->next_id, "Page.navigate", p);
    }
    b->state = ST_RUN;
}

static void handle_screencast(CtBrowser *b, const cJSON *params)
{
    const cJSON *data = cJSON_GetObjectItemCaseSensitive(params, "data");
    if (!cJSON_IsString(data))
        return;
    size_t bin_len = 0;
    uint8_t *bin = b64_decode(data->valuestring, strlen(data->valuestring),
                              &bin_len);
    if (!bin)
        return;
    uint8_t *rgba = NULL;
    int w = 0, h = 0;
    if (jpeg_to_rgba(bin, bin_len, &rgba, &w, &h) && rgba && b->cb.on_frame)
        b->cb.on_frame(b->user, rgba, w, h);
    free(rgba);
    free(bin);

    const cJSON *sid = cJSON_GetObjectItemCaseSensitive(params, "sessionId");
    if (cJSON_IsString(sid)) {
        cJSON *p = cJSON_CreateObject();
        cJSON_AddStringToObject(p, "sessionId", sid->valuestring);
        send_cmd(b, ++b->next_id, "Page.screencastFrameAck", p);
    }
}

static void handle_message(CtBrowser *b, const char *text)
{
    cJSON *m = cJSON_Parse(text);
    if (!m)
        return;
    const cJSON *id = cJSON_GetObjectItemCaseSensitive(m, "id");
    const cJSON *method = cJSON_GetObjectItemCaseSensitive(m, "method");
    const cJSON *result = cJSON_GetObjectItemCaseSensitive(m, "result");

    if (cJSON_IsNumber(id)) {
        int i = id->valueint;
        if (i == b->create_id && b->state == ST_TARGET) {
            const cJSON *tid = result ? cJSON_GetObjectItemCaseSensitive(
                                            result, "targetId")
                                      : NULL;
            if (cJSON_IsString(tid)) {
                b->attach_id = ++b->next_id;
                cJSON *p = cJSON_CreateObject();
                cJSON_AddStringToObject(p, "targetId", tid->valuestring);
                cJSON_AddBoolToObject(p, "flatten", true);
                send_cmd(b, b->attach_id, "Target.attachToTarget", p);
                b->state = ST_ATTACH;
            }
        } else if (i == b->attach_id && b->state == ST_ATTACH) {
            const cJSON *sid = result ? cJSON_GetObjectItemCaseSensitive(
                                            result, "sessionId")
                                      : NULL;
            if (cJSON_IsString(sid)) {
                snprintf(b->session_id, sizeof b->session_id, "%s",
                         sid->valuestring);
                start_session(b);
            }
        } else if (i == b->eval_id) {
            const cJSON *r = result ? cJSON_GetObjectItemCaseSensitive(
                                          result, "result")
                                    : NULL;
            const cJSON *v = r ? cJSON_GetObjectItemCaseSensitive(r, "value")
                               : NULL;
            if (cJSON_IsString(v) && b->cb.on_title)
                b->cb.on_title(b->user, v->valuestring);
        }
    } else if (cJSON_IsString(method)) {
        const char *mn = method->valuestring;
        const cJSON *params = cJSON_GetObjectItemCaseSensitive(m, "params");
        if (!strcmp(mn, "Page.screencastFrame") && params)
            handle_screencast(b, params);
    }
    cJSON_Delete(m);
}

/* parse complete websocket frames from rbuf; calls handle_message */
static void ws_feed(CtBrowser *b)
{
    for (;;) {
        if (b->rlen < 2)
            return;
        const unsigned char *p = (const unsigned char *)b->rbuf;
        size_t hl = 2;
        uint64_t plen = p[1] & 0x7f;
        bool masked = (p[1] & 0x80) != 0;
        if (plen == 126) {
            if (b->rlen < 4)
                return;
            plen = ((uint64_t)p[2] << 8) | p[3];
            hl = 4;
        } else if (plen == 127) {
            if (b->rlen < 10)
                return;
            plen = 0;
            for (int i = 0; i < 8; i++)
                plen = (plen << 8) | p[2 + i];
            hl = 10;
        }
        const unsigned char *mask = NULL;
        if (masked) {
            if (b->rlen < hl + 4)
                return;
            mask = p + hl;
            hl += 4;
        }
        if (plen > WS_RBUF_MAX || b->rlen < hl + plen)
            return;
        const unsigned char *payload = p + hl;
        uint8_t *plain = NULL;
        const uint8_t *data = payload;
        if (masked) {
            plain = malloc(plen ? (size_t)plen : 1);
            if (!plain)
                return;
            for (uint64_t i = 0; i < plen; i++)
                plain[i] = payload[i] ^ mask[i % 4];
            data = plain;
        }
        unsigned opcode = p[0] & 0x0f;
        bool fin = (p[0] & 0x80) != 0;

        if (opcode == 0x9) { /* ping -> pong */
            ws_send_pong(b, data, (size_t)plen);
        } else if (opcode == 0x8) {
            b->dead = true;
        } else if (opcode == 0x1 || opcode == 0x2 || opcode == 0x0) {
            if (opcode != 0x0) {
                b->flen = 0;
            }
            if (b->flen + (size_t)plen + 1 > b->fcap) {
                size_t cap = b->fcap ? b->fcap : 4096;
                while (cap < b->flen + (size_t)plen + 1)
                    cap *= 2;
                char *nf = realloc(b->frag, cap);
                if (!nf) {
                    free(plain);
                    return;
                }
                b->frag = nf;
                b->fcap = cap;
            }
            if (plen) {
                memcpy(b->frag + b->flen, data, (size_t)plen);
                b->flen += (size_t)plen;
            }
            if (fin) {
                b->frag[b->flen] = '\0';
                handle_message(b, b->frag);
                b->flen = 0;
            }
        }
        free(plain);
        size_t used = hl + (size_t)plen;
        memmove(b->rbuf, b->rbuf + used, b->rlen - used);
        b->rlen -= used;
    }
}

/* ---------------------------------------------------------------- lifecycle */

static void b64_encode16(const uint8_t in[16], char out[25])
{
    static const char t[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int o = 0;
    for (int i = 0; i < 16; i += 3) {
        uint32_t a = in[i];
        uint32_t b = i + 1 < 16 ? in[i + 1] : 0;
        uint32_t c = i + 2 < 16 ? in[i + 2] : 0;
        uint32_t v = (a << 16) | (b << 8) | c;
        out[o++] = t[(v >> 18) & 63];
        out[o++] = t[(v >> 12) & 63];
        out[o++] = i + 1 < 16 ? t[(v >> 6) & 63] : '=';
        out[o++] = i + 2 < 16 ? t[v & 63] : '=';
    }
    out[o] = '\0';
}

static void send_handshake(CtBrowser *b)
{
    uint8_t rnd[16] = {0};
    int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        ssize_t r = read(fd, rnd, sizeof rnd);
        (void)r;
        close(fd);
    } else {
        uint64_t now = ct_now_ms();
        for (int i = 0; i < 16; i++)
            rnd[i] = (uint8_t)(now >> (i % 8 * 8));
    }
    char key[25];
    b64_encode16(rnd, key);

    char req[1024];
    int n = snprintf(req, sizeof req,
                     "GET %s HTTP/1.1\r\n"
                     "Host: 127.0.0.1:%d\r\n"
                     "Upgrade: websocket\r\n"
                     "Connection: Upgrade\r\n"
                     "Sec-WebSocket-Key: %s\r\n"
                     "Sec-WebSocket-Version: 13\r\n"
                     "Origin: http://localhost\r\n\r\n",
                     b->ws_path, b->port, key);
    ws_send_raw(b, req, (size_t)n);
}

static bool spawn_child(CtBrowser *b, bool no_sandbox)
{
    int pipefd[2];
    if (pipe2(pipefd, O_CLOEXEC | O_NONBLOCK) < 0)
        return false;

    b->pid = fork();
    if (b->pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return false;
    }
    if (b->pid == 0) {
        int nullfd = open("/dev/null", O_RDWR);
        if (nullfd >= 0) {
            dup2(nullfd, 0);
            dup2(nullfd, 1);
            if (nullfd > 2)
                close(nullfd);
        }
        dup2(pipefd[1], 2);
        if (pipefd[1] > 2)
            close(pipefd[1]);
        close(pipefd[0]);
        setsid();
        signal(SIGPIPE, SIG_DFL);

        const char *argv[42];
        int argc = 0;
        argv[argc++] = b->browser_bin;
        argv[argc++] = "--headless=new";
        argv[argc++] = "--remote-debugging-port=0";
        argv[argc++] = "--remote-allow-origins=*";
        argv[argc++] = "--no-first-run";
        argv[argc++] = "--disable-gpu";
        argv[argc++] = "--disable-dev-shm-usage";
        if (no_sandbox)
            argv[argc++] = "--no-sandbox";
        char udd[700];
        snprintf(udd, sizeof udd, "--user-data-dir=%s", b->profile_dir);
        argv[argc++] = udd;

        const char *extra = getenv("CTERM_BROWSER_ARGS");
        if (extra && *extra) {
            char *copy = strdup(extra);
            char *save = NULL;
            for (char *tok = strtok_r(copy, " ", &save);
                 tok && argc < (int)(sizeof argv / sizeof argv[0]) - 2;
                 tok = strtok_r(NULL, " ", &save))
                argv[argc++] = tok;
            /* copy is intentionally not freed: argv entries point into it */
        }
        argv[argc++] = "about:blank";
        argv[argc] = NULL;
        execvp(b->browser_bin, (char *const *)argv);
        fprintf(stderr, "cannot exec %s: %s\n", b->browser_bin,
                strerror(errno));
        _exit(127);
    }

    close(pipefd[1]);
    if (b->err_fd >= 0)
        close(b->err_fd);
    b->err_fd = pipefd[0];
    b->dead = false;
    b->state = ST_PORT;
    b->start_ms = ct_now_ms();
    b->err_lines = 0;
    return true;
}

CtBrowser *ct_browser_spawn(const char *url, const CtBrowserCallbacks *cb,
                            void *user, char *err, size_t errsz)
{
    CtBrowser *b = calloc(1, sizeof *b);
    if (!b) {
        snprintf(err, errsz, "out of memory");
        return NULL;
    }
    b->cb = *cb;
    b->user = user;
    b->tcp_fd = -1;
    b->err_fd = -1;
    b->state = ST_PORT;
    b->start_ms = ct_now_ms();
    b->vw = 800;
    b->vh = 600;
    size_t ulen = url && *url ? strlen(url) : 0;
    if (ulen >= sizeof b->start_url)
        ulen = sizeof b->start_url - 1;
    memcpy(b->start_url, url && *url ? url : "about:blank", ulen);
    b->start_url[ulen] = '\0';
    memcpy(b->title, b->start_url, ulen + 1);

    snprintf(b->profile_dir, sizeof b->profile_dir,
             "/tmp/cterm-browser-%d", (int)getpid());
    mkdir(b->profile_dir, 0700);
    snprintf(b->port_file, sizeof b->port_file, "%s/DevToolsActivePort",
             b->profile_dir);

    b->timer_fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (b->timer_fd >= 0) {
        struct itimerspec its;
        memset(&its, 0, sizeof its);
        its.it_interval.tv_nsec = 16 * 1000000L;
        its.it_value.tv_nsec = 16 * 1000000L;
        timerfd_settime(b->timer_fd, 0, &its, NULL);
    }

    const char *bin = getenv("CTERM_BROWSER");
    if (!bin || !*bin)
        bin = "chromium";
    snprintf(b->browser_bin, sizeof b->browser_bin, "%s", bin);

    if (!spawn_child(b, false)) {
        snprintf(err, errsz, "fork failed: %s", strerror(errno));
        ct_browser_destroy(b);
        return NULL;
    }

    if (b->cb.on_title)
        b->cb.on_title(b->user, b->title);
    return b;
}

void ct_browser_destroy(CtBrowser *b)
{
    if (!b)
        return;
    if (b->pid > 0) {
        kill(b->pid, SIGTERM);
        waitpid(b->pid, NULL, WNOHANG);
        b->pid = 0;
    }
    if (b->tcp_fd >= 0)
        close(b->tcp_fd);
    if (b->err_fd >= 0)
        close(b->err_fd);
    if (b->timer_fd >= 0)
        close(b->timer_fd);
    free(b->rbuf);
    free(b->frag);
    free(b);
}

int ct_browser_fd(const CtBrowser *b)
{
    if (!b)
        return -1;
    if (b->tcp_fd >= 0)
        return b->tcp_fd;
    return b->timer_fd;
}

bool ct_browser_dead(CtBrowser *b)
{
    if (!b)
        return true;
    if (b->dead)
        return true;
    if (b->pid > 0) {
        int st;
        pid_t r = waitpid(b->pid, &st, WNOHANG);
        if (r == b->pid) {
            b->dead = true;
            b->pid = 0;
            b->exit_code = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
        } else if (r < 0 && errno == ECHILD && kill(b->pid, 0) < 0) {
            b->dead = true;
            b->pid = 0;
            b->exit_code = -1;
        }
    }
    return b->dead;
}

bool ct_browser_ready(const CtBrowser *b)
{
    return b && b->state == ST_RUN && !b->dead;
}

static void set_status(CtBrowser *b, const char *fmt, ...)
{
    char msg[320];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    if (strcmp(msg, b->errmsg) == 0)
        return;
    snprintf(b->errmsg, sizeof b->errmsg, "%s", msg);
    if (b->cb.on_status)
        b->cb.on_status(b->user, b->errmsg);
}

static void drain_err(CtBrowser *b)
{
    if (b->err_fd < 0)
        return;
    char buf[2048];
    ssize_t r = read(b->err_fd, buf, sizeof buf - 1);
    if (r <= 0)
        return;
    buf[r] = '\0';
    char *save = NULL;
    for (char *line = strtok_r(buf, "\n", &save); line;
         line = strtok_r(NULL, "\n", &save)) {
        while (*line == '\r' || *line == ' ')
            line++;
        if (!*line)
            continue;
        if (b->err_lines < 12)
            CT_WARN("browser: %s", line);
        b->err_lines++;
        snprintf(b->errmsg, sizeof b->errmsg, "chromium: %s", line);
    }
    if (b->cb.on_status && b->errmsg[0])
        b->cb.on_status(b->user, b->errmsg);
}

static void flush_send(CtBrowser *b)
{
    if (b->slen == 0 || b->tcp_fd < 0)
        return;
    ssize_t w = send(b->tcp_fd, b->sbuf, b->slen, MSG_DONTWAIT | MSG_NOSIGNAL);
    if (w > 0) {
        memmove(b->sbuf, b->sbuf + w, b->slen - (size_t)w);
        b->slen -= (size_t)w;
    }
}

static void try_port_file(CtBrowser *b)
{
    struct stat st;
    if (stat(b->port_file, &st) != 0 || st.st_size <= 0)
        return;
    FILE *fp = fopen(b->port_file, "r");
    if (!fp)
        return;
    char line1[64] = {0}, line2[256] = {0};
    if (!fgets(line1, sizeof line1, fp) ||
        !fgets(line2, sizeof line2, fp)) {
        fclose(fp);
        return;
    }
    fclose(fp);
    int port = atoi(line1);
    size_t n = strlen(line2);
    while (n > 0 && (line2[n - 1] == '\n' || line2[n - 1] == '\r'))
        line2[--n] = '\0';
    if (port <= 0 || n == 0)
        return;
    if (n >= sizeof b->ws_path)
        n = sizeof b->ws_path - 1;
    memcpy(b->ws_path, line2, n);
    b->ws_path[n] = '\0';
    b->port = port;

    int fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return;
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons((uint16_t)port);
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int r = connect(fd, (struct sockaddr *)&sa, sizeof sa);
    if (r < 0 && errno != EINPROGRESS) {
        close(fd);
        return;
    }
    b->tcp_fd = fd;
    b->state = ST_TCP;
}

static void try_connect_done(CtBrowser *b)
{
    int soerr = 0;
    socklen_t len = sizeof soerr;
    if (getsockopt(b->tcp_fd, SOL_SOCKET, SO_ERROR, &soerr, &len) < 0)
        return;
    if (soerr != 0) {
        close(b->tcp_fd);
        b->tcp_fd = -1;
        b->state = ST_PORT;
        return;
    }
    send_handshake(b);
    b->state = ST_OPEN;
}

static void try_handshake_done(CtBrowser *b)
{
    size_t pos = 0;
    for (; pos + 4 <= b->rlen; pos++) {
        if (b->rbuf[pos] == '\r' && b->rbuf[pos + 1] == '\n' &&
            b->rbuf[pos + 2] == '\r' && b->rbuf[pos + 3] == '\n')
            break;
    }
    if (pos + 4 > b->rlen)
        return;
    size_t used = pos + 4;
    bool ok = false;
    for (size_t i = 0; i + 3 < used; i++) {
        if (b->rbuf[i] == ' ' && b->rbuf[i + 1] == '1' &&
            b->rbuf[i + 2] == '0' && b->rbuf[i + 3] == '1' &&
            (i + 4 >= used || b->rbuf[i + 4] == ' ')) {
            ok = true;
            break;
        }
    }
    if (!ok) {
        b->dead = true;
        return;
    }
    memmove(b->rbuf, b->rbuf + used, b->rlen - used);
    b->rlen -= used;

    b->create_id = ++b->next_id;
    cJSON *p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "url", "about:blank");
    send_cmd(b, b->create_id, "Target.createTarget", p);
    b->state = ST_TARGET;
}

void ct_browser_pump(CtBrowser *b)
{
    if (!b || b->dead)
        return;
    if (b->timer_fd >= 0) {
        uint64_t ticks;
        while (read(b->timer_fd, &ticks, sizeof ticks) > 0)
            ;
    }
    drain_err(b);
    uint64_t now = ct_now_ms();
    if (ct_browser_dead(b)) {
        if (b->attempts == 0 && b->state <= ST_TCP) {
            CT_WARN("browser: first launch failed, retrying with --no-sandbox");
            spawn_child(b, true);
            b->attempts = 1;
            return;
        }
        set_status(b, "chromium exited (code %d)", b->exit_code);
        return;
    }
    if (b->state != ST_RUN && now - b->start_ms > START_TIMEOUT_MS) {
        CT_WARN("browser: start timeout in state %d", b->state);
        set_status(b, "chromium start timeout (no DevTools)");
        b->dead = true;
        return;
    }
    if (b->state == ST_PORT)
        try_port_file(b);
    if (b->state == ST_TCP)
        try_connect_done(b);

    if (b->tcp_fd >= 0) {
        flush_send(b);
        for (;;) {
            if (b->rlen >= WS_RBUF_MAX)
                return;
            if (b->rlen + 1 > b->rcap) {
                size_t cap = b->rcap ? b->rcap : 16384;
                while (cap < b->rlen + 65536)
                    cap *= 2;
                char *nb = realloc(b->rbuf, cap);
                if (!nb)
                    return;
                b->rbuf = nb;
                b->rcap = cap;
            }
            ssize_t r = recv(b->tcp_fd, b->rbuf + b->rlen, b->rcap - b->rlen,
                             MSG_DONTWAIT);
            if (r > 0) {
                b->rlen += (size_t)r;
                continue;
            }
            if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
                break;
            CT_WARN("browser: socket closed (r=%zd errno=%d)", r, errno);
            set_status(b, "chromium connection closed");
            b->dead = true;
            return;
        }
        if (b->state == ST_OPEN)
            try_handshake_done(b);
        if (b->state == ST_TARGET || b->state == ST_ATTACH ||
            b->state == ST_RUN)
            ws_feed(b);
    }

    if (b->state == ST_RUN && now - b->last_title_ms > TITLE_POLL_MS) {
        b->last_title_ms = now;
        b->eval_id = ++b->next_id;
        cJSON *p = cJSON_CreateObject();
        cJSON_AddStringToObject(p, "expression", "document.title");
        cJSON_AddBoolToObject(p, "returnByValue", true);
        send_cmd(b, b->eval_id, "Runtime.evaluate", p);
    }
}

void ct_browser_resize(CtBrowser *b, int w, int h)
{
    if (!b || w <= 0 || h <= 0)
        return;
    if (w == b->vw && h == b->vh)
        return;
    b->vw = w;
    b->vh = h;
    if (b->state == ST_RUN)
        start_screencast(b);
}

void ct_browser_navigate(CtBrowser *b, const char *url)
{
    if (!b || !url || !*url)
        return;
    snprintf(b->start_url, sizeof b->start_url, "%s", url);
    if (b->state == ST_RUN) {
        cJSON *p = cJSON_CreateObject();
        cJSON_AddStringToObject(p, "url", url);
        send_cmd(b, ++b->next_id, "Page.navigate", p);
    }
}

void ct_browser_command(CtBrowser *b, const char *cmd)
{
    if (!ct_browser_ready(b) || !cmd)
        return;
    const char *js = NULL;
    if (!strcmp(cmd, "back"))
        js = "history.back()";
    else if (!strcmp(cmd, "forward"))
        js = "history.forward()";
    else if (!strcmp(cmd, "reload"))
        js = "location.reload()";
    if (!js)
        return;
    cJSON *p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "expression", js);
    send_cmd(b, ++b->next_id, "Runtime.evaluate", p);
}

/* ------------------------------------------------------------------ input */

bool ct_browser_key(CtBrowser *b, uint32_t keysym, uint8_t mods, bool pressed,
                    bool repeat)
{
    (void)repeat;
    if (!ct_browser_ready(b) || keysym == 0)
        return false;
    bool plain = ((keysym >= 0x20 && keysym <= 0x7e) ||
                  (keysym >= 0xa0 && keysym <= 0x10ffff)) &&
                 !(mods & (CT_MOD_CTRL | CT_MOD_ALT | CT_MOD_SUPER));
    if (plain)
        return false; /* text arrives via ct_browser_text */

    char key[16], code[32];
    int vk = 0;
    key_for_sym(keysym, key, sizeof key, code, sizeof code, &vk);
    if (!key[0] && !code[0])
        return false;

    cJSON *p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "type", pressed ? "keyDown" : "keyUp");
    cJSON_AddNumberToObject(p, "modifiers", cdp_mods(mods));
    if (key[0])
        cJSON_AddStringToObject(p, "key", key);
    if (code[0])
        cJSON_AddStringToObject(p, "code", code);
    if (vk)
        cJSON_AddNumberToObject(p, "windowsVirtualKeyCode", vk);
    send_cmd(b, ++b->next_id, "Input.dispatchKeyEvent", p);
    return true;
}

void ct_browser_text(CtBrowser *b, const char *utf8)
{
    if (!ct_browser_ready(b) || !utf8 || !*utf8)
        return;
    cJSON *p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "type", "char");
    cJSON_AddStringToObject(p, "text", utf8);
    send_cmd(b, ++b->next_id, "Input.dispatchKeyEvent", p);
}

void ct_browser_paste(CtBrowser *b, const char *utf8)
{
    ct_browser_text(b, utf8);
}

void ct_browser_mouse(CtBrowser *b, int action, int button, int x, int y,
                      uint8_t mods, int clicks)
{
    if (!ct_browser_ready(b))
        return;
    cJSON *p = cJSON_CreateObject();
    const char *type = action == CT_MOUSE_PRESS
                           ? "mousePressed"
                           : action == CT_MOUSE_RELEASE ? "mouseReleased"
                                                        : "mouseMoved";
    cJSON_AddStringToObject(p, "type", type);
    cJSON_AddNumberToObject(p, "x", x);
    cJSON_AddNumberToObject(p, "y", y);
    cJSON_AddNumberToObject(p, "modifiers", cdp_mods(mods));
    if (action != CT_MOUSE_MOVE) {
        const char *btn = button == 1 ? "left" : button == 2 ? "middle"
                                                             : "right";
        cJSON_AddStringToObject(p, "button", btn);
        cJSON_AddNumberToObject(p, "clickCount", clicks > 0 ? clicks : 1);
        cJSON_AddNumberToObject(p, "buttons",
                                action == CT_MOUSE_PRESS ? 1 << (button - 1)
                                                         : 0);
    }
    send_cmd(b, ++b->next_id, "Input.dispatchMouseEvent", p);
}

void ct_browser_wheel(CtBrowser *b, int x, int y, float delta_x, float delta_y)
{
    if (!ct_browser_ready(b))
        return;
    cJSON *p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "type", "mouseWheel");
    cJSON_AddNumberToObject(p, "x", x);
    cJSON_AddNumberToObject(p, "y", y);
    cJSON_AddNumberToObject(p, "deltaX", delta_x);
    cJSON_AddNumberToObject(p, "deltaY", delta_y);
    send_cmd(b, ++b->next_id, "Input.dispatchMouseEvent", p);
}
