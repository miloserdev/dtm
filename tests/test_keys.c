#include "dtm/keys.h"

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
    DtmConfig cfg;
    dtm_config_defaults(&cfg);
    CHECK(cfg.nkeybinds > 40);

    DtmKeys keys;
    dtm_keys_init(&keys, &cfg, false);
    CHECK(keys.len > 40);

    DtmAction act;
    CHECK(dtm_keys_action(&keys, DTM_MODE_NORMAL, 't',
                         DTM_MOD_CTRL | DTM_MOD_SHIFT, &act));
    CHECK(act.id == DTM_ACT_TAB_NEW);

    /* Uppercase keysyms normalize to the same binding. */
    CHECK(dtm_keys_action(&keys, DTM_MODE_NORMAL, 'T',
                         DTM_MOD_CTRL | DTM_MOD_SHIFT, &act));
    CHECK(act.id == DTM_ACT_TAB_NEW);

    CHECK(dtm_keys_action(&keys, DTM_MODE_NORMAL, 'x', DTM_MOD_ALT, &act));
    CHECK(act.id == DTM_ACT_COMMAND_OPEN);

    CHECK(dtm_keys_action(&keys, DTM_MODE_NORMAL, XKB_KEY_Next, DTM_MOD_ALT,
                         &act));
    CHECK(act.id == DTM_ACT_PANE_NEXT);

    CHECK(dtm_keys_action(&keys, DTM_MODE_NORMAL, XKB_KEY_Tab, DTM_MOD_CTRL,
                         &act));
    CHECK(act.id == DTM_ACT_PANE_NEXT);
    CHECK(dtm_keys_action(&keys, DTM_MODE_NORMAL, XKB_KEY_Tab,
                         DTM_MOD_CTRL | DTM_MOD_SHIFT, &act));
    CHECK(act.id == DTM_ACT_PANE_PREV);

    CHECK(dtm_keys_action(&keys, DTM_MODE_PANE, XKB_KEY_Tab, 0, &act));
    CHECK(act.id == DTM_ACT_PANE_NEXT);
    CHECK(dtm_keys_action(&keys, DTM_MODE_PANE, XKB_KEY_Tab, DTM_MOD_SHIFT,
                         &act));
    CHECK(act.id == DTM_ACT_PANE_PREV);

    CHECK(dtm_keys_action(&keys, DTM_MODE_NORMAL, XKB_KEY_F6, 0, &act));
    CHECK(act.id == DTM_ACT_THEME_TOGGLE);

    const char *key = dtm_keys_key_for_action(&keys, DTM_MODE_NORMAL, "tab.new");
    CHECK(key && strcmp(key, "ctrl+shift+t") == 0);
    key = dtm_keys_key_for_action(&keys, DTM_MODE_NORMAL, "command.open");
    CHECK(key && (strcmp(key, "alt+x") == 0 ||
                  strcmp(key, "ctrl+shift+p") == 0));

    CHECK(dtm_keys_action(&keys, DTM_MODE_PANE, 'n', 0, &act));
    CHECK(act.id == DTM_ACT_PANE_SPLIT_H);

    CHECK(dtm_keys_action(&keys, DTM_MODE_SCROLL, 'g', DTM_MOD_SHIFT, &act));
    CHECK(act.id == DTM_ACT_SCROLL_BOTTOM);

    CHECK(dtm_keys_action(&keys, DTM_MODE_RESIZE, XKB_KEY_h, 0, &act));
    CHECK(act.id == DTM_ACT_PANE_RESIZE_LEFT);

    CHECK(!dtm_keys_action(&keys, DTM_MODE_NORMAL, 'p', 0, &act));

    /* A user override wins because lookups run backwards. */
    for (int i = 0; i < cfg.nkeybinds; i++) {
        if (strcmp(cfg.keybinds[i].mode, "normal") == 0 &&
            strcmp(cfg.keybinds[i].key, "ctrl+shift+t") == 0)
            snprintf(cfg.keybinds[i].action, sizeof cfg.keybinds[i].action,
                     "quit");
    }
    dtm_keys_free(&keys);
    dtm_keys_init(&keys, &cfg, false);
    CHECK(dtm_keys_action(&keys, DTM_MODE_NORMAL, 't',
                         DTM_MOD_CTRL | DTM_MOD_SHIFT, &act));
    CHECK(act.id == DTM_ACT_QUIT);

    DtmAction parsed;
    CHECK(dtm_action_parse("tab.send:7", &parsed));
    CHECK(parsed.id == DTM_ACT_TAB_SEND && parsed.arg == 7);
    CHECK(dtm_action_parse("view.navigate@https://example.com", &parsed));
    CHECK(parsed.id == DTM_ACT_VIEW_NAVIGATE &&
          strcmp(parsed.payload, "https://example.com") == 0);
    CHECK(dtm_action_parse("bars.toggle", &parsed));
    CHECK(parsed.id == DTM_ACT_BARS_TOGGLE);
    CHECK(dtm_action_parse("view.back", &parsed));
    CHECK(parsed.id == DTM_ACT_VIEW_BACK);
    CHECK(dtm_action_parse("view.forward", &parsed));
    CHECK(parsed.id == DTM_ACT_VIEW_FORWARD);
    CHECK(dtm_action_parse("view.reload", &parsed));
    CHECK(parsed.id == DTM_ACT_VIEW_RELOAD);

    /* tty profile hints resolve through the loaded tty bindings */
    dtm_keys_free(&keys);
    dtm_keys_init(&keys, &cfg, true);
    const char *hint =
        dtm_keys_key_for_action(&keys, DTM_MODE_NORMAL, "tab.send:1");
    CHECK(hint && strcmp(hint, "super+shift+1") == 0);
    hint = dtm_keys_key_for_action(&keys, DTM_MODE_NORMAL, "tab.select:3");
    CHECK(hint && strcmp(hint, "super+3") == 0);

    dtm_keys_free(&keys);
    dtm_config_free(&cfg);

    if (failures) {
        fprintf(stderr, "%d test(s) failed\n", failures);
        return 1;
    }
    printf("all key tests passed\n");
    return 0;
}
