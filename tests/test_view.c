#include "dtm/pane.h"

#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>

static int failures;

#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                    \
        }                                                                  \
    } while (0)

static int redraws;
static char last_title[256];

static void h_redraw(void *user)
{
    (void)user;
    redraws++;
}

static void h_title(void *user, const char *title)
{
    (void)user;
    snprintf(last_title, sizeof last_title, "%s", title);
}

static void h_bell(void *user)
{
    (void)user;
}

static bool h_clip_get(void *user, char *buf, size_t cap)
{
    (void)user;
    (void)buf;
    (void)cap;
    return false;
}

static bool h_clip_set(void *user, const char *text)
{
    (void)user;
    (void)text;
    return false;
}

static bool scene_has_image(const DtmScene *s)
{
    for (int i = 0; i < s->len; i++)
        if (s->cmds[i].type == DTM_DRAW_IMAGE)
            return true;
    return false;
}

int main(int argc, char **argv)
{
    const char *image = argc > 1 ? argv[1] : NULL;
    DtmConfig cfg;
    dtm_config_defaults(&cfg);
    dtm_views_init();

    char type[24];
    const char *arg = NULL;
    CHECK(dtm_view_parse_spec(NULL, type, sizeof type, &arg));
    CHECK(strcmp(type, "terminal") == 0 && arg == NULL);
    CHECK(dtm_view_parse_spec("picture:/tmp/a.png", type, sizeof type, &arg));
    CHECK(strcmp(type, "picture") == 0 && arg &&
          strcmp(arg, "/tmp/a.png") == 0);
    CHECK(!dtm_view_parse_spec(":", type, sizeof type, &arg));

    DtmViewHost host = {
        .user = NULL,
        .redraw = h_redraw,
        .title = h_title,
        .bell = h_bell,
        .clipboard_get = h_clip_get,
        .clipboard_set = h_clip_set,
    };

    char err[256] = {0};
    CHECK(dtm_view_create("nope", NULL, &host, &cfg, err, sizeof err) == NULL);
    CHECK(err[0] != '\0');

    if (image && access(image, R_OK) != 0)
        image = NULL;
    if (image) {
        err[0] = '\0';
        DtmPaneView *img = dtm_view_create("picture", image, &host, &cfg, err,
                                         sizeof err);
        CHECK(img != NULL);
        if (img) {
            CHECK(strcmp(img->vt->type, "picture") == 0);
            CHECK(img->vt->title && img->vt->title(img)[0] != '\0');
            img->vt->layout(img, (DtmRect){0, 0, 800, 600}, 11, 24);

            DtmScene sc;
            dtm_scene_init(&sc);
            dtm_scene_reset(&sc, 1200, 760, cfg.bg);
            img->vt->render(img, &sc, &cfg, true);
            CHECK(scene_has_image(&sc));

            int row = 0, col = 0, style = 0;
            bool visible = true;
            if (img->vt->cursor_info)
                img->vt->cursor_info(img, &row, &col, &style, &visible);
            CHECK(!visible);
            CHECK(img->vt->selection(img) == NULL);

            CHECK(img->vt->key(img, XKB_KEY_plus, 0, true, false));
            img->vt->scroll(img, 3, 400, 300);
            img->vt->mouse(img, DTM_MOUSE_PRESS, 1, 100, 100, 0, 1);
            img->vt->mouse(img, DTM_MOUSE_MOVE, 1, 140, 120, 0, 1);
            img->vt->mouse(img, DTM_MOUSE_RELEASE, 1, 140, 120, 0, 1);
            CHECK(img->vt->fd(img) < 0);
            CHECK(!img->vt->dead(img));

            int before = redraws;
            img->vt->key(img, XKB_KEY_0, 0, true, false);
            CHECK(redraws > before);

            img->vt->destroy(img);
            dtm_scene_free(&sc);
        }
    }

    err[0] = '\0';
    DtmPaneView *term = dtm_view_create("terminal", "/bin/true", &host, &cfg,
                                      err, sizeof err);
    CHECK(term != NULL);
    if (term) {
        CHECK(strcmp(term->vt->type, "terminal") == 0);
        term->vt->layout(term, (DtmRect){0, 0, 880, 480}, 11, 24);

        DtmScene sc;
        dtm_scene_init(&sc);
        dtm_scene_reset(&sc, 1200, 760, cfg.bg);
        term->vt->render(term, &sc, &cfg, true);
        CHECK(term->vt->fd(term) >= 0);

        int row = 0, col = 0, style = 0;
        bool visible = false;
        CHECK(term->vt->cursor_info(term, &row, &col, &style, &visible));
        CHECK(visible);
        CHECK(term->vt->key(term, XKB_KEY_Up, 0, true, false));
        CHECK(!term->vt->key(term, 'a', 0, true, false));
        term->vt->text(term, "x");
        term->vt->paste(term, "y");
        term->vt->mouse(term, DTM_MOUSE_PRESS, 1, 5, 5, 0, 1);
        term->vt->mouse(term, DTM_MOUSE_RELEASE, 1, 5, 5, 0, 1);

        term->vt->destroy(term);
        dtm_scene_free(&sc);
    }

    dtm_config_free(&cfg);

    if (failures) {
        fprintf(stderr, "%d test(s) failed\n", failures);
        return 1;
    }
    printf("all view tests passed\n");
    return 0;
}
