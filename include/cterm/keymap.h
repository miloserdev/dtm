#ifndef CTERM_KEYMAP_H
#define CTERM_KEYMAP_H

#include "cterm/common.h"

/* Map an XKB keysym to DOM key/code strings and a Windows virtual key. */
void ct_keymap_lookup(uint32_t keysym, char *key, size_t key_sz, char *code,
                      size_t code_sz, int *vk);

#endif
