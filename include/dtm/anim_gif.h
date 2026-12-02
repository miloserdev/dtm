#ifndef DTM_ANIM_GIF_H
#define DTM_ANIM_GIF_H

#include "dtm/common.h"

typedef struct DtmGifAnim DtmGifAnim;

/* Decode an animated GIF fully into RGBA8888 frames with per-frame delays.
 * Returns NULL when giflib support is not compiled in or the file is
 * unreadable/corrupt. */
DtmGifAnim *dtm_gif_load(const char *path, char *err, size_t errsz);
void dtm_gif_free(DtmGifAnim *g);
int dtm_gif_width(const DtmGifAnim *g);
int dtm_gif_height(const DtmGifAnim *g);
int dtm_gif_frames(const DtmGifAnim *g);
const uint8_t *dtm_gif_frame(const DtmGifAnim *g, int idx); /* RGBA8888 */
int dtm_gif_delay_ms(const DtmGifAnim *g, int idx);          /* 20..10000 */

#endif
