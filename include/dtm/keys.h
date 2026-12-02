#ifndef DTM_KEYS_H
#define DTM_KEYS_H

#include "dtm/common.h"
#include "dtm/config.h"
#include "dtm/input.h"
#include "dtm/actions.h"

typedef struct {
    uint32_t key;     /* normalized XKB keysym */
    uint8_t mods;     /* DTM_MOD_* */
    DtmMode mode;
    DtmAction action;
    char key_str[64];     /* original binding string for hints */
    char action_text[256];/* backing storage for action.payload */
} DtmBinding;

typedef struct {
    DtmBinding *items;
    int len;
} DtmKeys;

/* tty=true also loads cfg->tty_keybinds (higher priority, DWM-style). */
void dtm_keys_init(DtmKeys *keys, const DtmConfig *cfg, bool tty);
void dtm_keys_free(DtmKeys *keys);
bool dtm_keys_action(const DtmKeys *keys, DtmMode mode, uint32_t keysym,
                    uint8_t mods, DtmAction *out);
const char *dtm_keys_key_for_action(const DtmKeys *keys, DtmMode mode,
                                   const char *action);

#endif
