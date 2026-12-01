#ifndef CTERM_VT_H
#define CTERM_VT_H

#include "cterm/common.h"

typedef struct {
    int32_t params[16];
    int nparams;
    char priv;        /* 0 or one of '?', '<', '>', '=' */
    char inter[4];    /* intermediate bytes, NUL-terminated */
    int ninter;
    char final;
} CtCsi;

typedef struct {
    void *user;
    void (*print)(void *user, uint32_t cp);
    void (*execute)(void *user, uint8_t byte);
    void (*csi)(void *user, const CtCsi *csi);
    void (*esc)(void *user, uint8_t final, const char *inter);
    void (*osc)(void *user, const char *data, size_t len);
} CtVtHost;

typedef enum {
    CT_VT_GROUND = 0,
    CT_VT_ESC,
    CT_VT_ESC_INTER,
    CT_VT_CSI_ENTRY,
    CT_VT_CSI_PARAM,
    CT_VT_CSI_INTER,
    CT_VT_CSI_IGNORE,
    CT_VT_OSC,
    CT_VT_OSC_ESC,
    CT_VT_IGNORE,
    CT_VT_IGNORE_ESC,
} CtVtState;

typedef struct {
    CtVtState state;
    CtVtHost host;

    int32_t params[16];
    int nparams;
    int32_t cur;
    bool cur_set;
    char priv;
    char inter[4];
    int ninter;

    uint32_t u8_cp;
    int u8_need;
    int u8_have;

    char osc[2048];
    size_t osc_len;
    bool osc_overflow;
} CtVt;

void ct_vt_init(CtVt *vt, CtVtHost host);
void ct_vt_reset(CtVt *vt);
void ct_vt_feed(CtVt *vt, const uint8_t *data, size_t n);

#endif
