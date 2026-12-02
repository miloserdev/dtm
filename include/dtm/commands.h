#ifndef DTM_COMMANDS_H
#define DTM_COMMANDS_H

#include "dtm/common.h"

typedef struct {
    void *user;
    void (*apply)(void *user, const char *action);
    void (*output)(void *user, const char *text);
} DtmCommandHost;

#define DTM_COMPLETION_MAX 32

typedef struct {
    const char *items[DTM_COMPLETION_MAX];
    int count;
    int start, end;      /* byte span of the token being completed */
    char common[64];     /* longest common prefix */
} DtmCompletion;

typedef struct {
    const char *category;
    const char *label;
    const char *description;
    const char *command;   /* engine line; ends with ' ' when needs_arg */
    const char *action;    /* optional action id for key hints */
    bool needs_arg;
    const char *submenu;   /* optional nested palette id */
} DtmPaletteItem;

const DtmPaletteItem *dtm_commands_palette(int *count);
const DtmPaletteItem *dtm_commands_submenu(const char *id, int *count);

/* Executes one command line through args_dispatcher. Engine diagnostics are
 * captured and passed to host->output (filtered). Returns 0/-1. */
int dtm_commands_execute(DtmCommandHost *host, const char *line);

/* Structured completion: returns true when at least one candidate exists. */
bool dtm_commands_completions(const char *line, int cursor, DtmCompletion *out,
                             char *msg, size_t msg_cap);

/* Convenience helper: returns true if the line/cursor changed. `msg` receives
 * a candidate list or a hint. */
bool dtm_commands_complete(const char *line, int cursor, char *out_line,
                          size_t out_cap, int *out_cursor, char *msg,
                          size_t msg_cap);

#endif
