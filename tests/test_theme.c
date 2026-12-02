#include "dtm/config.h"
#include "dtm/theme.h"

#include <unistd.h>

static int failures;

#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                    \
        }                                                                  \
    } while (0)

int main(int argc, char **argv)
{
    const char *dark_path = argc > 1 ? argv[1] : NULL;
    const char *light_path = argc > 2 ? argv[2] : NULL;
    char err[256] = {0};

    DtmTheme d;
    CHECK(dark_path && dtm_theme_load_vscode(dark_path, false, &d, err,
                                            sizeof err));
    CHECK(!d.is_light);
    CHECK(d.bg.r == 0x19 && d.bg.g == 0x1a && d.bg.b == 0x1b);
    CHECK(d.palette[1].r == 0xcd && d.palette[1].g == 0x31 &&
          d.palette[1].b == 0x31);
    CHECK(d.quick_bg.r == 0x20 && d.quick_bg.g == 0x21);
    CHECK(d.quick_sel_bg.r == 0x29);
    CHECK(d.tab_active_bg.r == 0x12);
    CHECK(d.quick_match.r == 0x48);

    DtmTheme l;
    err[0] = '\0';
    CHECK(light_path && dtm_theme_load_vscode(light_path, true, &l, err,
                                             sizeof err));
    CHECK(l.is_light);
    CHECK(l.bg.r == 0xff && l.bg.g == 0xff && l.bg.b == 0xff);
    CHECK(l.fg.r == 0x33);
    CHECK(l.quick_sel_bg.r == 0x00 && l.quick_sel_bg.b == 0xcc);
    CHECK(l.tab_active_bg.r == 0xff);

    DtmTheme missing;
    CHECK(!dtm_theme_load_vscode("/nonexistent/theme.json", false, &missing,
                                err, sizeof err));
    CHECK(!missing.is_light);

    if (dark_path) {
        char tmp[] = "/tmp/dtm-theme-inc-XXXXXX";
        int fd = mkstemp(tmp);
        if (fd >= 0) {
            FILE *f = fdopen(fd, "w");
            fprintf(f,
                    "{\"type\":\"dark\",\"include\":\"%s\",\"colors\":{"
                    "\"editor.background\":\"#010203\"}}",
                    dark_path);
            fclose(f);
            DtmTheme inc;
            err[0] = '\0';
            CHECK(dtm_theme_load_vscode(tmp, false, &inc, err, sizeof err));
            CHECK(inc.bg.r == 0x01 && inc.bg.g == 0x02 && inc.bg.b == 0x03);
            CHECK(inc.palette[2].g == 0xbc);
            unlink(tmp);
        }
    }

    DtmConfig cfg;
    dtm_config_defaults(&cfg);
    cfg.bg.a = 0xe6;
    dtm_config_apply_theme(&cfg, &d, true);
    CHECK(cfg.theme_dark);
    CHECK(cfg.bg.r == 0x19 && cfg.bg.a == 0xe6);
    CHECK(cfg.fg.r == 0xcc);
    CHECK(cfg.palette[1].r == 0xcd);
    CHECK(cfg.border_active.r == 0x39);
    CHECK(cfg.theme.quick_bg.r == 0x20);
    dtm_config_free(&cfg);

    if (failures) {
        fprintf(stderr, "%d test(s) failed\n", failures);
        return 1;
    }
    printf("all theme tests passed\n");
    return 0;
}
