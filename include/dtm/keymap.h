#ifndef DTM_KEYMAP_H
#define DTM_KEYMAP_H

#include "dtm/common.h"

/* Map an XKB keysym to DOM key/code strings and a Windows virtual key. */
void dtm_keymap_lookup(uint32_t keysym, char *key, size_t key_sz, char *code,
                      size_t code_sz, int *vk);

#endif
