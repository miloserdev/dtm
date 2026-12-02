#include "dtm/commands.h"

static int failures;

#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                    \
        }                                                                  \
    } while (0)

typedef struct {
    char actions[16][256];
    int nactions;
    char output[4096];
} Mock;

static void mock_apply(void *user, const char *action)
{
    Mock *m = user;
    if (m->nactions < (int)DTM_ARRAY_LEN(m->actions))
        snprintf(m->actions[m->nactions++], sizeof m->actions[0], "%s",
                 action);
}

static void mock_output(void *user, const char *text)
{
    Mock *m = user;
    snprintf(m->output, sizeof m->output, "%s", text);
}

static void reset(Mock *m)
{
    memset(m, 0, sizeof *m);
}

int main(void)
{
    Mock m;
    DtmCommandHost host = {
        .user = &m,
        .apply = mock_apply,
        .output = mock_output,
    };

    reset(&m);
    CHECK(dtm_commands_execute(&host, "tab new") == 0);
    CHECK(m.nactions == 1 && strcmp(m.actions[0], "tab.new") == 0);

    reset(&m);
    CHECK(dtm_commands_execute(&host, "tab c") == 0);
    CHECK(m.nactions == 1 && strcmp(m.actions[0], "tab.close") == 0);

    reset(&m);
    CHECK(dtm_commands_execute(&host, "pane focus l") == 0);
    CHECK(m.nactions == 1 && strcmp(m.actions[0], "pane.focus_left") == 0);

    reset(&m);
    CHECK(dtm_commands_execute(&host, "pane next") == 0);
    CHECK(m.nactions == 1 && strcmp(m.actions[0], "pane.next") == 0);

    reset(&m);
    CHECK(dtm_commands_execute(&host, "pane prev") == 0);
    CHECK(m.nactions == 1 && strcmp(m.actions[0], "pane.prev") == 0);

    reset(&m);
    CHECK(dtm_commands_execute(&host, "tab select 3") == 0);
    CHECK(m.nactions == 1 && strcmp(m.actions[0], "tab.select:3") == 0);

    reset(&m);
    CHECK(dtm_commands_execute(&host, "view rename My cool view") == 0);
    CHECK(m.nactions == 1 &&
          strcmp(m.actions[0], "view.rename@My cool view") == 0);

    reset(&m);
    CHECK(dtm_commands_execute(&host, "view auto") == 0);
    CHECK(m.nactions == 1 && strcmp(m.actions[0], "view.autoname") == 0);

    reset(&m);
    CHECK(dtm_commands_execute(&host, "view names") == 0);
    CHECK(m.nactions == 1 && strcmp(m.actions[0], "viewnames.toggle") == 0);

    reset(&m);
    CHECK(dtm_commands_execute(&host, "view align right") == 0);
    CHECK(m.nactions == 1 && strcmp(m.actions[0], "view.align@right") == 0);

    reset(&m);
    CHECK(dtm_commands_execute(&host, "view change dummy") == 0);
    CHECK(m.nactions == 1 && strcmp(m.actions[0], "view.change@dummy") == 0);

    reset(&m);
    CHECK(dtm_commands_execute(&host, "view change picture /tmp/a.png") == 0);
    CHECK(m.nactions == 1 &&
          strcmp(m.actions[0], "view.change@picture:/tmp/a.png") == 0);

    reset(&m);
    CHECK(dtm_commands_execute(&host, "pane split-image /tmp/a.png") == 0);
    CHECK(m.nactions == 1 &&
          strcmp(m.actions[0], "pane.split_horizontal@image:/tmp/a.png") == 0);

    reset(&m);
    CHECK(dtm_commands_execute(&host, "image /tmp/b.png") == 0);
    CHECK(m.nactions == 1 &&
          strcmp(m.actions[0], "tab.new@image:/tmp/b.png") == 0);

    reset(&m);
    CHECK(dtm_commands_execute(&host, "mode r") == 0);
    CHECK(m.nactions == 1 && strcmp(m.actions[0], "mode.resize") == 0);

    reset(&m);
    CHECK(dtm_commands_execute(&host, "theme toggle") == 0);
    CHECK(m.nactions == 1 && strcmp(m.actions[0], "theme.toggle") == 0);

    reset(&m);
    CHECK(dtm_commands_execute(&host, "tab select 999") == 0);
    CHECK(m.nactions == 0);
    CHECK(strstr(m.output, "usage:") != NULL);

    reset(&m);
    CHECK(dtm_commands_execute(&host, "nope") < 0);
    CHECK(strstr(m.output, "unknown command") != NULL);

    reset(&m);
    CHECK(dtm_commands_execute(&host, "pane") == 0);
    CHECK(m.nactions == 0);
    CHECK(strstr(m.output, "available commands") != NULL);
    CHECK(strstr(m.output, "split-horizontal") != NULL);

    reset(&m);
    CHECK(dtm_commands_execute(&host, "help") == 0);
    CHECK(m.nactions == 0);
    CHECK(strstr(m.output, "tab") != NULL);
    CHECK(strstr(m.output, "pane") != NULL);

    reset(&m);
    CHECK(dtm_commands_execute(&host, "help pane") == 0);
    CHECK(m.nactions == 0);
    CHECK(strstr(m.output, "split-image") != NULL);
    CHECK(strstr(m.output, "tab management") == NULL);

    char out[256];
    int pos = 0;
    char msg[512];
    reset(&m);
    bool changed = dtm_commands_complete("ta", 2, out, sizeof out, &pos, msg,
                                        sizeof msg);
    CHECK(changed && strcmp(out, "tab ") == 0 && pos == 4);

    changed = dtm_commands_complete("tab c", 5, out, sizeof out, &pos, msg,
                                   sizeof msg);
    CHECK(changed && strcmp(out, "tab close ") == 0 && pos == 10);

    changed = dtm_commands_complete("tab n", 5, out, sizeof out, &pos, msg,
                                   sizeof msg);
    CHECK(changed && strcmp(out, "tab ne") == 0 && pos == 6);
    CHECK(strstr(msg, "new") != NULL && strstr(msg, "next") != NULL);

    changed = dtm_commands_complete("pane ", 5, out, sizeof out, &pos, msg,
                                   sizeof msg);
    CHECK(!changed);
    CHECK(strstr(msg, "split-horizontal") != NULL);

    changed = dtm_commands_complete("pane s", 6, out, sizeof out, &pos, msg,
                                   sizeof msg);
    CHECK(changed && strcmp(out, "pane split-") == 0);
    CHECK(strstr(msg, "split-image") != NULL);

    DtmCompletion cc;
    msg[0] = '\0';
    CHECK(dtm_commands_completions("pan", 3, &cc, msg, sizeof msg));
    CHECK(cc.count == 1 && strcmp(cc.items[0], "pane") == 0);
    CHECK(cc.start == 0 && cc.end == 3 && strcmp(cc.common, "pane") == 0);

    CHECK(dtm_commands_completions("pane ", 5, &cc, msg, sizeof msg));
    CHECK(cc.count >= 3 && cc.start == 5 && cc.end == 5);
    CHECK(cc.common[0] == '\0');

    CHECK(dtm_commands_completions("pane s", 6, &cc, msg, sizeof msg));
    CHECK(cc.count == 3 && strcmp(cc.common, "split-") == 0);

    CHECK(dtm_commands_completions("tab n", 5, &cc, msg, sizeof msg));
    CHECK(cc.count == 2 && strcmp(cc.common, "ne") == 0);

    CHECK(!dtm_commands_completions("zzz", 3, &cc, msg, sizeof msg));
    CHECK(strstr(msg, "no matches") != NULL);

    int pc = 0;
    const DtmPaletteItem *pal = dtm_commands_palette(&pc);
    CHECK(pal != NULL && pc > 20);
    for (int i = 0; i < pc; i++) {
        CHECK(pal[i].label && pal[i].label[0]);
        if (pal[i].submenu) {
            int sc = 0;
            const DtmPaletteItem *sub = dtm_commands_submenu(pal[i].submenu,
                                                           &sc);
            CHECK(sub != NULL && sc > 0);
            continue;
        }
        CHECK(pal[i].command && pal[i].command[0]);
        if (pal[i].needs_arg) {
            size_t n = strlen(pal[i].command);
            CHECK(n > 0 && pal[i].command[n - 1] == ' ');
        } else {
            reset(&m);
            CHECK(dtm_commands_execute(&host, pal[i].command) == 0);
        }
    }

    if (failures) {
        fprintf(stderr, "%d test(s) failed\n", failures);
        return 1;
    }
    printf("all command tests passed\n");
    return 0;
}
