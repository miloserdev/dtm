#ifndef DTM_VT_H
#define DTM_VT_H

#include "dtm/common.h"

typedef struct {
    int32_t params[16];
    int nparams;
    char priv;        /* 0 or one of '?', '<', '>', '=' */
    char inter[4];    /* intermediate bytes, NUL-terminated */
    int ninter;
    char final;
} DtmCsi;

typedef struct {
    void *user;
    void (*print)(void *user, uint32_t cp);
    void (*execute)(void *user, uint8_t byte);
    void (*csi)(void *user, const DtmCsi *csi);
    void (*esc)(void *user, uint8_t final, const char *inter);
    void (*osc)(void *user, const char *data, size_t len);
} DtmVtHost;

typedef enum {
    DTM_VT_GROUND = 0,
    DTM_VT_ESC,
    DTM_VT_ESC_INTER,
    DTM_VT_CSI_ENTRY,
    DTM_VT_CSI_PARAM,
    DTM_VT_CSI_INTER,
    DTM_VT_CSI_IGNORE,
    DTM_VT_OSC,
    DTM_VT_OSC_ESC,
    DTM_VT_IGNORE,
    DTM_VT_IGNORE_ESC,
} DtmVtState;

typedef struct {
    DtmVtState state;
    DtmVtHost host;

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
} DtmVt;

void dtm_vt_init(DtmVt *vt, DtmVtHost host);
void dtm_vt_reset(DtmVt *vt);
void dtm_vt_feed(DtmVt *vt, const uint8_t *data, size_t n);

#endif
