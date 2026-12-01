#include "cterm/app.h"
#include "cterm/backend.h"
#include "cterm/cef_browser.h"
#include "cterm/config.h"

#include <getopt.h>
#include <locale.h>

static void usage(const char *argv0)
{
    printf("usage: %s [options]\n", argv0);
    printf("\n");
    printf("  -c, --config PATH    path to cterm.json\n");
    printf("  -b, --backend NAME   auto|sdl|x11|wayland|kmsdrm|fb|dri\n");
    printf("  -d, --display NAME   DRM connector (DP-1, eDP-1, HDMI-A-1, auto)\n");
    printf("  -D, --device PATH    DRM card (/dev/dri/cardN) or framebuffer path\n");
    printf("  -m, --mode MODE      preferred|max|WxH[@R]  (e.g. 5120x1440)\n");
    printf("  -s, --scale VALUE    fb/dri UI+font scale (e.g. 1.5)\n");
    printf("      --list-displays  list DRM connectors and modes\n");
    printf("  -h, --help           show this help\n");
}

int main(int argc, char **argv)
{
    {
        int rc = ct_cef_subprocess(argc, argv);
        if (rc >= 0)
            return rc;
        for (int i = 1; i < argc; i++) {
            if (strncmp(argv[i], "--type=", 7) == 0) {
                /* CEF subprocess without a loadable library: exit quietly
                 * instead of falling through to getopt usage spam. */
                return 1;
            }
        }
    }
    enum { OPT_LIST_DISPLAYS = 1000 };
    static const struct option longopts[] = {
        {"config", required_argument, NULL, 'c'},
        {"backend", required_argument, NULL, 'b'},
        {"display", required_argument, NULL, 'd'},
        {"device", required_argument, NULL, 'D'},
        {"mode", required_argument, NULL, 'm'},
        {"scale", required_argument, NULL, 's'},
        {"list-displays", no_argument, NULL, OPT_LIST_DISPLAYS},
        {"help", no_argument, NULL, 'h'},
        {NULL, 0, NULL, 0},
    };

    const char *path = NULL;
    const char *backend = NULL;
    const char *display = NULL;
    const char *device = NULL;
    const char *mode = NULL;
    const char *scale = NULL;
    bool list_displays = false;

    opterr = 0;
    int opt;
    while ((opt = getopt_long(argc, argv, "c:b:d:D:m:s:h", longopts, NULL)) != -1) {
        switch (opt) {
        case 'c': path = optarg; break;
        case 'b': backend = optarg; break;
        case 'd': display = optarg; break;
        case 'D': device = optarg; break;
        case 'm': mode = optarg; break;
        case 's': scale = optarg; break;
        case OPT_LIST_DISPLAYS: list_displays = true; break;
        case 'h': usage(argv[0]); return 0;
        default: usage(argv[0]); return 2;
        }
    }
    if (optind < argc) {
        fprintf(stderr, "%s: unexpected argument '%s'\n", argv[0],
                argv[optind]);
        usage(argv[0]);
        return 2;
    }

    setlocale(LC_ALL, "");

    if (list_displays)
        return ct_drm_list_displays(stdout) > 0 ? 0 : 1;

    CtConfig cfg;
    char err[512] = {0};
    if (!ct_config_load(&cfg, path, err, sizeof err)) {
        CT_ERR("%s", err[0] ? err : "failed to load config");
        return 1;
    }
    if (err[0])
        CT_LOG("%s", err);
    if (backend)
        snprintf(cfg.backend, sizeof cfg.backend, "%s", backend);
    if (display)
        snprintf(cfg.display_connector, sizeof cfg.display_connector, "%s",
                 display);
    if (device)
        snprintf(cfg.display_device, sizeof cfg.display_device, "%s",
                 device);
    if (mode)
        snprintf(cfg.display_mode, sizeof cfg.display_mode, "%s", mode);
    if (scale) {
        char *end = NULL;
        float v = strtof(scale, &end);
        if (!end || *end != '\0' || v < 0.5f || v > 4.0f) {
            fprintf(stderr, "%s: invalid scale '%s'\n", argv[0], scale);
            return 2;
        }
        cfg.display_scale = v;
    }

    int rc = ct_app_run(&cfg);
    ct_config_free(&cfg);
    return rc;
}
