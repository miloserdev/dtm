#include "dtm/keys.h"

#include <strings.h>
#include <xkbcommon/xkbcommon.h>
#include <xkbcommon/xkbcommon-keysyms.h>

typedef struct {
    const char *name;
    uint32_t sym;
} KeySynonym;

static const KeySynonym k_synonyms[] = {
    {"esc", XKB_KEY_Escape},
    {"escape", XKB_KEY_Escape},
    {"return", XKB_KEY_Return},
    {"enter", XKB_KEY_Return},
    {"backspace", XKB_KEY_BackSpace},
    {"bs", XKB_KEY_BackSpace},
    {"tab", XKB_KEY_Tab},
    {"space", XKB_KEY_space},
    {"pageup", XKB_KEY_Prior},
    {"pgup", XKB_KEY_Prior},
    {"pagedown", XKB_KEY_Next},
    {"pgdn", XKB_KEY_Next},
    {"insert", XKB_KEY_Insert},
    {"ins", XKB_KEY_Insert},
    {"delete", XKB_KEY_Delete},
    {"del", XKB_KEY_Delete},
    {"home", XKB_KEY_Home},
    {"end", XKB_KEY_End},
    {"left", XKB_KEY_Left},
    {"right", XKB_KEY_Right},
    {"up", XKB_KEY_Up},
    {"down", XKB_KEY_Down},
    {"plus", XKB_KEY_plus},
    {"minus", XKB_KEY_minus},
    {"equal", XKB_KEY_equal},
    {"comma", XKB_KEY_comma},
    {"period", XKB_KEY_period},
    {"slash", XKB_KEY_slash},
    {"backslash", XKB_KEY_backslash},
    {"semicolon", XKB_KEY_semicolon},
    {"apostrophe", XKB_KEY_apostrophe},
    {"grave", XKB_KEY_grave},
    {"bracketleft", XKB_KEY_bracketleft},
    {"bracketright", XKB_KEY_bracketright},
};

static uint32_t normalize_key(uint32_t sym)
{
    if (sym >= 'A' && sym <= 'Z')
        return sym + 32;
    return sym;
}

static uint32_t parse_key_name(const char *name)
{
    for (size_t i = 0; i < DTM_ARRAY_LEN(k_synonyms); i++) {
        if (strcasecmp(name, k_synonyms[i].name) == 0)
            return k_synonyms[i].sym;
    }
    uint32_t sym = xkb_keysym_from_name(name, XKB_KEYSYM_CASE_INSENSITIVE);
    if (sym == XKB_KEY_NoSymbol && name[0] && !name[1])
        sym = (uint32_t)(unsigned char)name[0];
    return sym;
}

static bool parse_binding(const char *spec, uint32_t *key, uint8_t *mods,
                          char *err, size_t errsz)
{
    char buf[64];
    snprintf(buf, sizeof buf, "%s", spec);
    *key = 0;
    *mods = 0;
    char keytok[32] = {0};

    char *save = NULL;
    for (char *tok = strtok_r(buf, "+", &save); tok;
         tok = strtok_r(NULL, "+", &save)) {
        if (strcasecmp(tok, "ctrl") == 0 || strcasecmp(tok, "control") == 0)
            *mods |= DTM_MOD_CTRL;
        else if (strcasecmp(tok, "shift") == 0)
            *mods |= DTM_MOD_SHIFT;
        else if (strcasecmp(tok, "alt") == 0 || strcasecmp(tok, "meta") == 0 ||
                 strcasecmp(tok, "option") == 0)
            *mods |= DTM_MOD_ALT;
        else if (strcasecmp(tok, "super") == 0 || strcasecmp(tok, "logo") == 0 ||
                 strcasecmp(tok, "win") == 0 || strcasecmp(tok, "cmd") == 0)
            *mods |= DTM_MOD_SUPER;
        else
            snprintf(keytok, sizeof keytok, "%s", tok);
    }

    if (!keytok[0]) {
        snprintf(err, errsz, "keybinding '%s' has no key", spec);
        return false;
    }
    uint32_t sym = parse_key_name(keytok);
    if (sym == 0) {
        snprintf(err, errsz, "keybinding '%s': unknown key '%s'", spec, keytok);
        return false;
    }
    *key = normalize_key(sym);
    return true;
}

void dtm_keys_init(DtmKeys *keys, const DtmConfig *cfg, bool tty)
{
    memset(keys, 0, sizeof *keys);
    int total = cfg->nkeybinds;
    if (tty && cfg->tty_keybinds)
        total += cfg->ntty_keybinds;
    if (total <= 0)
        return;
    keys->items = calloc((size_t)total, sizeof *keys->items);
    if (!keys->items)
        return;

    for (int pass = 0; pass < 2; pass++) {
      const DtmKeybind *arr = pass == 0 ? cfg->keybinds : cfg->tty_keybinds;
      int count = pass == 0 ? cfg->nkeybinds : (tty ? cfg->ntty_keybinds : 0);
      for (int i = 0; i < count; i++) {
        const DtmKeybind *src = &arr[i];
        uint32_t key;
        uint8_t mods;
        char err[128];
        if (!parse_binding(src->key, &key, &mods, err, sizeof err)) {
            DTM_WARN("%s", err);
            continue;
        }
        DtmAction action;
        if (!dtm_action_parse(src->action, &action)) {
            DTM_WARN("keybinding '%s': unknown action '%s'", src->key,
                    src->action);
            continue;
        }
        DtmMode mode = dtm_mode_from_name(src->mode[0] ? src->mode : "normal",
                                        DTM_MODE_NORMAL);
        DtmBinding *b = &keys->items[keys->len++];
        b->key = key;
        b->mods = mods;
        b->mode = mode;
        b->action = action;
        snprintf(b->key_str, sizeof b->key_str, "%s", src->key);
        const char *payload = action.payload;
        snprintf(b->action_text, sizeof b->action_text, "%s", src->action);
        if (payload)
            b->action.payload = b->action_text + (payload - src->action);
      }
    }
}

void dtm_keys_free(DtmKeys *keys)
{
    free(keys->items);
    keys->items = NULL;
    keys->len = 0;
}

bool dtm_keys_action(const DtmKeys *keys, DtmMode mode, uint32_t keysym,
                    uint8_t mods, DtmAction *out)
{
    if (!out || keysym == 0)
        return false;
    uint32_t key = normalize_key(keysym);
    uint8_t m = mods & (DTM_MOD_SHIFT | DTM_MOD_CTRL | DTM_MOD_ALT | DTM_MOD_SUPER);
    for (int i = keys->len - 1; i >= 0; i--) {
        const DtmBinding *b = &keys->items[i];
        if (b->key == key && b->mods == m && b->mode == mode) {
            *out = b->action;
            return true;
        }
    }
    return false;
}

const char *dtm_keys_key_for_action(const DtmKeys *keys, DtmMode mode,
                                   const char *action)
{
    if (!action || !*action)
        return NULL;
    for (int i = 0; i < keys->len; i++) {
        const DtmBinding *b = &keys->items[i];
        if (b->mode == mode && strcmp(b->action_text, action) == 0)
            return b->key_str;
    }
    return NULL;
}
