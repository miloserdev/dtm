#ifndef CTERM_BACKEND_FB_CONVERT_H
#define CTERM_BACKEND_FB_CONVERT_H

#include <stdint.h>
#include <linux/fb.h>

static inline uint32_t fb_pack_channel(int v, int len, int off)
{
    if (len <= 0)
        return 0;
    if (len > 8)
        len = 8;
    return ((uint32_t)(v >> (8 - len))) << off;
}

/* XRGB8888 pixel -> driver layout for 16/24/32 bpp framebuffers. */
static inline uint32_t fb_convert_pixel(uint32_t p, int bpp,
                                        const struct fb_bitfield *red,
                                        const struct fb_bitfield *green,
                                        const struct fb_bitfield *blue,
                                        const struct fb_bitfield *transp)
{
    uint32_t v = fb_pack_channel((int)((p >> 16) & 0xFF), red->length,
                                 red->offset) |
                 fb_pack_channel((int)((p >> 8) & 0xFF), green->length,
                                 green->offset) |
                 fb_pack_channel((int)(p & 0xFF), blue->length,
                                 blue->offset);
    if (bpp == 32 && transp && transp->length > 0)
        v |= fb_pack_channel(0xFF, transp->length, transp->offset);
    return v;
}

#endif
