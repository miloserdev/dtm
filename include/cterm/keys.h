#ifndef CTERM_KEYS_H
#define CTERM_KEYS_H

#include "cterm/common.h"
#include "cterm/config.h"
#include "cterm/input.h"
#include "cterm/actions.h"

typedef struct {
    uint32_t key;     /* normalized XKB keysym */
    uint8_t mods;     /* CT_MOD_* */
    CtMode mode;
    CtAction action;
    char key_str[64];     /* original binding string for hints */
    char action_text[256];/* backing storage for action.payload */
} CtBinding;

typedef struct {
    CtBinding *items;
    int len;
} CtKeys;

/* tty=true also loads cfg->tty_keybinds (higher priority, DWM-style). */
void ct_keys_init(CtKeys *keys, const CtConfig *cfg, bool tty);
void ct_keys_free(CtKeys *keys);
bool ct_keys_action(const CtKeys *keys, CtMode mode, uint32_t keysym,
                    uint8_t mods, CtAction *out);
const char *ct_keys_key_for_action(const CtKeys *keys, CtMode mode,
                                   const char *action);

#endif
