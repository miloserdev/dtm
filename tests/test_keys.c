#include "cterm/keys.h"

#include <xkbcommon/xkbcommon-keysyms.h>

static int failures;

#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                    \
        }                                                                  \
    } while (0)

int main(void)
{
    CtConfig cfg;
    ct_config_defaults(&cfg);
    CHECK(cfg.nkeybinds > 40);

    CtKeys keys;
    ct_keys_init(&keys, &cfg, false);
    CHECK(keys.len > 40);

    CtAction act;
    CHECK(ct_keys_action(&keys, CT_MODE_NORMAL, 't',
                         CT_MOD_CTRL | CT_MOD_SHIFT, &act));
    CHECK(act.id == CT_ACT_TAB_NEW);

    /* Uppercase keysyms normalize to the same binding. */
    CHECK(ct_keys_action(&keys, CT_MODE_NORMAL, 'T',
                         CT_MOD_CTRL | CT_MOD_SHIFT, &act));
    CHECK(act.id == CT_ACT_TAB_NEW);

    CHECK(ct_keys_action(&keys, CT_MODE_NORMAL, 'x', CT_MOD_ALT, &act));
    CHECK(act.id == CT_ACT_COMMAND_OPEN);

    CHECK(ct_keys_action(&keys, CT_MODE_NORMAL, XKB_KEY_Next, CT_MOD_ALT,
                         &act));
    CHECK(act.id == CT_ACT_PANE_NEXT);

    CHECK(ct_keys_action(&keys, CT_MODE_NORMAL, XKB_KEY_Tab, CT_MOD_CTRL,
                         &act));
    CHECK(act.id == CT_ACT_PANE_NEXT);
    CHECK(ct_keys_action(&keys, CT_MODE_NORMAL, XKB_KEY_Tab,
                         CT_MOD_CTRL | CT_MOD_SHIFT, &act));
    CHECK(act.id == CT_ACT_PANE_PREV);

    CHECK(ct_keys_action(&keys, CT_MODE_PANE, XKB_KEY_Tab, 0, &act));
    CHECK(act.id == CT_ACT_PANE_NEXT);
    CHECK(ct_keys_action(&keys, CT_MODE_PANE, XKB_KEY_Tab, CT_MOD_SHIFT,
                         &act));
    CHECK(act.id == CT_ACT_PANE_PREV);

    CHECK(ct_keys_action(&keys, CT_MODE_NORMAL, XKB_KEY_F6, 0, &act));
    CHECK(act.id == CT_ACT_THEME_TOGGLE);

    const char *key = ct_keys_key_for_action(&keys, CT_MODE_NORMAL, "tab.new");
    CHECK(key && strcmp(key, "ctrl+shift+t") == 0);
    key = ct_keys_key_for_action(&keys, CT_MODE_NORMAL, "command.open");
    CHECK(key && (strcmp(key, "alt+x") == 0 ||
                  strcmp(key, "ctrl+shift+p") == 0));

    CHECK(ct_keys_action(&keys, CT_MODE_PANE, 'n', 0, &act));
    CHECK(act.id == CT_ACT_PANE_SPLIT_H);

    CHECK(ct_keys_action(&keys, CT_MODE_SCROLL, 'g', CT_MOD_SHIFT, &act));
    CHECK(act.id == CT_ACT_SCROLL_BOTTOM);

    CHECK(ct_keys_action(&keys, CT_MODE_RESIZE, XKB_KEY_h, 0, &act));
    CHECK(act.id == CT_ACT_PANE_RESIZE_LEFT);

    CHECK(!ct_keys_action(&keys, CT_MODE_NORMAL, 'p', 0, &act));

    /* A user override wins because lookups run backwards. */
    for (int i = 0; i < cfg.nkeybinds; i++) {
        if (strcmp(cfg.keybinds[i].mode, "normal") == 0 &&
            strcmp(cfg.keybinds[i].key, "ctrl+shift+t") == 0)
            snprintf(cfg.keybinds[i].action, sizeof cfg.keybinds[i].action,
                     "quit");
    }
    ct_keys_free(&keys);
    ct_keys_init(&keys, &cfg, false);
    CHECK(ct_keys_action(&keys, CT_MODE_NORMAL, 't',
                         CT_MOD_CTRL | CT_MOD_SHIFT, &act));
    CHECK(act.id == CT_ACT_QUIT);

    ct_keys_free(&keys);
    ct_config_free(&cfg);

    if (failures) {
        fprintf(stderr, "%d test(s) failed\n", failures);
        return 1;
    }
    printf("all key tests passed\n");
    return 0;
}
