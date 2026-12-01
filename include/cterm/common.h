#ifndef CTERM_COMMON_H
#define CTERM_COMMON_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>

#define CT_ARRAY_LEN(a) ((int)(sizeof(a) / sizeof((a)[0])))

typedef struct {
    float x, y, w, h;
} CtRect;

typedef struct {
    uint8_t r, g, b, a;
} CtColor;

#define CT_RGBA(r, g, b, a) \
    ((CtColor){(uint8_t)(r), (uint8_t)(g), (uint8_t)(b), (uint8_t)(a)})
#define CT_RGB(r, g, b) CT_RGBA(r, g, b, 255)

static inline float ct_clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline int ct_clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline CtColor ct_color_mul(CtColor c, float k)
{
    float f = ct_clampf(k, 0.0f, 1.0f);
    return CT_RGBA(c.r * f, c.g * f, c.b * f, c.a);
}

static inline CtColor ct_color_alpha(CtColor c, float a)
{
    c.a = (uint8_t)(ct_clampf(a, 0.0f, 1.0f) * 255.0f + 0.5f);
    return c;
}

static inline CtColor ct_color_mix(CtColor a, CtColor b, float t)
{
    t = ct_clampf(t, 0.0f, 1.0f);
    return CT_RGBA(a.r + (b.r - a.r) * t,
                   a.g + (b.g - a.g) * t,
                   a.b + (b.b - a.b) * t,
                   a.a + (b.a - a.a) * t);
}

static inline CtColor ct_color_hex(const char *s, CtColor fallback)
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
    return CT_RGBA(r, g, b, a);
}

static inline CtRect ct_rect_inset(CtRect r, float inset)
{
    CtRect out = {r.x + inset, r.y + inset,
                  r.w - inset * 2.0f, r.h - inset * 2.0f};
    if (out.w < 0.0f) out.w = 0.0f;
    if (out.h < 0.0f) out.h = 0.0f;
    return out;
}

static inline bool ct_rect_contains(CtRect r, float x, float y)
{
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

/* Decodes one UTF-8 sequence. Returns bytes consumed (>=1) and sets *cp to
 * U+FFFD on invalid input. */
static inline int ct_utf8_decode(const char *s, int len, uint32_t *cp)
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

static inline uint64_t ct_now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static inline double ct_now_sec(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

#define CT_LOG(...) \
    do { fprintf(stderr, "[cterm] " __VA_ARGS__); fputc('\n', stderr); } while (0)
#define CT_WARN(...) \
    do { fprintf(stderr, "[cterm:warn] " __VA_ARGS__); fputc('\n', stderr); } while (0)
#define CT_ERR(...) \
    do { fprintf(stderr, "[cterm:error] " __VA_ARGS__); fputc('\n', stderr); } while (0)

#endif
