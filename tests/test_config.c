#include "dtm/config.h"

#include <unistd.h>

static int failures;

#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                    \
        }                                                                  \
    } while (0)

static const DtmKeybind *find_bind(const DtmConfig *cfg, const char *mode,
                                  const char *key)
{
    for (int i = 0; i < cfg->nkeybinds; i++) {
        if (strcmp(cfg->keybinds[i].mode, mode) == 0 &&
            strcmp(cfg->keybinds[i].key, key) == 0)
            return &cfg->keybinds[i];
    }
    return NULL;
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "configs/dtm.json";
    DtmConfig cfg;
    char err[256] = {0};

    CHECK(dtm_config_load(&cfg, path, err, sizeof err));
    CHECK(err[0] == '\0');
    CHECK(strcmp(cfg.backend, "auto") == 0);
    CHECK(strcmp(cfg.font_family, "UnifontExMono") == 0);
    CHECK(cfg.font_weight >= 100 && cfg.font_weight <= 900);
    CHECK(cfg.ui_font_weight >= 100 && cfg.ui_font_weight <= 900);
    CHECK(cfg.width == 1200 && cfg.height == 760);
    CHECK(cfg.opacity > 0.9f && cfg.opacity <= 1.0f);
    CHECK(cfg.glow > 0.0f);
    CHECK(cfg.tab_width >= 200);
    CHECK(cfg.tab_marquee);
    CHECK(cfg.theme_dark);
    CHECK(strstr(cfg.theme_dark_path, "vscode-dark-theme.json") != NULL);
    CHECK(strstr(cfg.theme_light_path, "vscode-light-theme.json") != NULL);
    CHECK(cfg.palette[0].r == 0x3b && cfg.palette[0].g == 0x42 &&
          cfg.palette[0].b == 0x52);
    CHECK(cfg.bg.a == 0xe6);
    CHECK(cfg.nkeybinds >= 60);

    const DtmKeybind *kb = find_bind(&cfg, "normal", "ctrl+shift+t");
    CHECK(kb && strcmp(kb->action, "tab.new") == 0);
    kb = find_bind(&cfg, "pane", "n");
    CHECK(kb && strcmp(kb->action, "pane.split_horizontal") == 0);
    kb = find_bind(&cfg, "normal", "alt+h");
    CHECK(kb && strcmp(kb->action, "pane.split_horizontal") == 0);
    kb = find_bind(&cfg, "normal", "alt+v");
    CHECK(kb && strcmp(kb->action, "pane.split_vertical") == 0);
    kb = find_bind(&cfg, "scroll", "g");
    CHECK(kb && strcmp(kb->action, "scroll.top") == 0);

    CHECK(!dtm_config_changed(&cfg));

    CHECK(dtm_config_reload(&cfg, err, sizeof err));
    CHECK(err[0] == '\0');
    CHECK(cfg.nkeybinds >= 60);

    dtm_config_free(&cfg);

    /* Explicit missing path fails but leaves a usable default config. */
    memset(&cfg, 0, sizeof cfg);
    err[0] = '\0';
    CHECK(!dtm_config_load(&cfg, "/nonexistent/dtm.json", err, sizeof err));
    CHECK(err[0] != '\0');
    CHECK(strcmp(cfg.backend, "auto") == 0);
    CHECK(cfg.font_size == 14);
    dtm_config_free(&cfg);

    /* Live reload must rebuild from defaults, not from the previous values. */
    {
        char tmp[] = "/tmp/dtm-config-reload-XXXXXX";
        int fd = mkstemp(tmp);
        CHECK(fd >= 0);
        if (fd >= 0) {
            FILE *f = fdopen(fd, "w");
            fprintf(f, "{\"backend\":\"auto\",\"keybindings\":["
                       "{\"key\":\"ctrl+alt+y\",\"action\":\"quit\"}]}");
            fclose(f);
            DtmConfig rc;
            err[0] = '\0';
            CHECK(dtm_config_load(&rc, tmp, err, sizeof err));
            CHECK(find_bind(&rc, "normal", "ctrl+alt+y") != NULL);
            usleep(2000);
            f = fopen(tmp, "w");
            fprintf(f, "{\"backend\":\"auto\"}");
            fclose(f);
            CHECK(dtm_config_reload(&rc, err, sizeof err));
            CHECK(find_bind(&rc, "normal", "ctrl+alt+y") == NULL);
            CHECK(strcmp(rc.font_family, "DejaVu Sans Mono") == 0);
            CHECK(find_bind(&rc, "normal", "ctrl+shift+t") != NULL);
            dtm_config_free(&rc);
            unlink(tmp);
        }
    }

    /* UI save must persist visibility and the active theme. */
    {
        char tmp[] = "/tmp/dtm-config-save-XXXXXX";
        int fd = mkstemp(tmp);
        CHECK(fd >= 0);
        if (fd >= 0) {
            FILE *f = fdopen(fd, "w");
            fprintf(f, "{\"backend\":\"auto\"}");
            fclose(f);
            DtmConfig sc;
            err[0] = '\0';
            CHECK(dtm_config_load(&sc, tmp, err, sizeof err));
            sc.show_tab_bar = false;
            sc.show_status_bar = false;
            sc.show_view_names = false;
            sc.view_name_align = DTM_ALIGN_RIGHT;
            sc.theme_dark = false;
            CHECK(dtm_config_save_ui(&sc, err, sizeof err));
            err[0] = '\0';
            CHECK(dtm_config_reload(&sc, err, sizeof err));
            CHECK(!sc.show_tab_bar && !sc.show_status_bar &&
                  !sc.show_view_names && !sc.theme_dark);
            CHECK(sc.view_name_align == DTM_ALIGN_RIGHT);
            dtm_config_free(&sc);
            unlink(tmp);
        }
    }

    if (failures) {
        fprintf(stderr, "%d test(s) failed\n", failures);
        return 1;
    }
    printf("all config tests passed\n");
    return 0;
}
