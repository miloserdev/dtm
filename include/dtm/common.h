#ifndef DTM_COMMON_H
#define DTM_COMMON_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>

#define DTM_ARRAY_LEN(a) ((int)(sizeof(a) / sizeof((a)[0])))

typedef struct {
    float x, y, w, h;
} DtmRect;

typedef struct {
    uint8_t r, g, b, a;
} DtmColor;

#define DTM_RGBA(r, g, b, a) \
    ((DtmColor){(uint8_t)(r), (uint8_t)(g), (uint8_t)(b), (uint8_t)(a)})
#define DTM_RGB(r, g, b) DTM_RGBA(r, g, b, 255)

static inline float dtm_clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline int dtm_clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline DtmColor dtm_color_mul(DtmColor c, float k)
{
    float f = dtm_clampf(k, 0.0f, 1.0f);
    return DTM_RGBA(c.r * f, c.g * f, c.b * f, c.a);
}

static inline DtmColor dtm_color_alpha(DtmColor c, float a)
{
    c.a = (uint8_t)(dtm_clampf(a, 0.0f, 1.0f) * 255.0f + 0.5f);
    return c;
}

static inline DtmColor dtm_color_mix(DtmColor a, DtmColor b, float t)
{
    t = dtm_clampf(t, 0.0f, 1.0f);
    return DTM_RGBA(a.r + (b.r - a.r) * t,
                   a.g + (b.g - a.g) * t,
                   a.b + (b.b - a.b) * t,
                   a.a + (b.a - a.a) * t);
}

static inline DtmColor dtm_color_hex(const char *s, DtmColor fallback)
{
    unsigned r, g, b, a = 255;
    size_t n;
    if (!s || !*s)
        return fallback;
    if (*s == '#')
        s++;
    n = strlen(s);
    if (n == 6) {
        if (sscanf(s, "%2x%2x%2x", &r, &g, &b) != 3)
            return fallback;
    } else if (n == 8) {
        if (sscanf(s, "%2x%2x%2x%2x", &r, &g, &b, &a) != 4)
            return fallback;
    } else {
        return fallback;
    }
    return DTM_RGBA(r, g, b, a);
}

static inline DtmRect dtm_rect_inset(DtmRect r, float inset)
{
    DtmRect out = {r.x + inset, r.y + inset,
                  r.w - inset * 2.0f, r.h - inset * 2.0f};
    if (out.w < 0.0f) out.w = 0.0f;
    if (out.h < 0.0f) out.h = 0.0f;
    return out;
}

static inline bool dtm_rect_contains(DtmRect r, float x, float y)
{
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

/* Decodes one UTF-8 sequence. Returns bytes consumed (>=1) and sets *cp to
 * U+FFFD on invalid input. */
static inline int dtm_utf8_decode(const char *s, int len, uint32_t *cp)
{
    const unsigned char *p = (const unsigned char *)s;
    if (!s || len <= 0 || !cp) {
        if (cp)
            *cp = 0;
        return 0;
    }
    unsigned char c = p[0];
    if (c < 0x80) {
        *cp = c;
        return 1;
    }
    int extra;
    uint32_t out;
    if ((c & 0xE0) == 0xC0) {
        out = c & 0x1F;
        extra = 1;
    } else if ((c & 0xF0) == 0xE0) {
        out = c & 0x0F;
        extra = 2;
    } else if ((c & 0xF8) == 0xF0) {
        out = c & 0x07;
        extra = 3;
    } else {
        *cp = 0xFFFD;
        return 1;
    }
    if (extra >= len) {
        *cp = 0xFFFD;
        return 1;
    }
    for (int i = 0; i < extra; i++) {
        if ((p[1 + i] & 0xC0) != 0x80) {
            *cp = 0xFFFD;
            return 1;
        }
        out = (out << 6) | (p[1 + i] & 0x3F);
    }
    uint32_t minimum = extra == 1 ? 0x80u : extra == 2 ? 0x800u : 0x10000u;
    if (out < minimum || out > 0x10FFFF ||
        (out >= 0xD800 && out <= 0xDFFF)) {
        *cp = 0xFFFD;
        return 1 + extra;
    }
    *cp = out;
    return 1 + extra;
}

static inline uint64_t dtm_now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static inline double dtm_now_sec(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

#define DTM_LOG(...) \
    do { fprintf(stderr, "[dtm] " __VA_ARGS__); fputc('\n', stderr); } while (0)
#define DTM_WARN(...) \
    do { fprintf(stderr, "[dtm:warn] " __VA_ARGS__); fputc('\n', stderr); } while (0)
#define DTM_ERR(...) \
    do { fprintf(stderr, "[dtm:error] " __VA_ARGS__); fputc('\n', stderr); } while (0)

#endif
