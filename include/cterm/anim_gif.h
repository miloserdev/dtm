#ifndef CTERM_ANIM_GIF_H
#define CTERM_ANIM_GIF_H

#include "cterm/common.h"

typedef struct CtGifAnim CtGifAnim;

/* Decode an animated GIF fully into RGBA8888 frames with per-frame delays.
 * Returns NULL when giflib support is not compiled in or the file is
 * unreadable/corrupt. */
CtGifAnim *ct_gif_load(const char *path, char *err, size_t errsz);
void ct_gif_free(CtGifAnim *g);
int ct_gif_width(const CtGifAnim *g);
int ct_gif_height(const CtGifAnim *g);
int ct_gif_frames(const CtGifAnim *g);
const uint8_t *ct_gif_frame(const CtGifAnim *g, int idx); /* RGBA8888 */
int ct_gif_delay_ms(const CtGifAnim *g, int idx);          /* 20..10000 */

#endif
