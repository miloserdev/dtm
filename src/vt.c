#include "dtm/vt.h"

static void csi_reset(DtmVt *vt)
{
    vt->nparams = 0;
    vt->cur = 0;
    vt->cur_set = false;
    vt->priv = 0;
    vt->ninter = 0;
    vt->inter[0] = '\0';
}

static void csi_push(DtmVt *vt)
{
    if (vt->nparams < (int)DTM_ARRAY_LEN(vt->params))
        vt->params[vt->nparams++] = vt->cur_set ? vt->cur : -1;
    vt->cur = 0;
    vt->cur_set = false;
}

static void csi_dispatch(DtmVt *vt, char final)
{
    if (vt->cur_set || vt->nparams > 0)
        csi_push(vt);
    DtmCsi csi = {0};
    csi.nparams = vt->nparams;
    memcpy(csi.params, vt->params, (size_t)vt->nparams * sizeof vt->params[0]);
    csi.priv = vt->priv;
    csi.ninter = vt->ninter;
    memcpy(csi.inter, vt->inter, sizeof csi.inter);
    csi.final = final;
    if (vt->host.csi)
        vt->host.csi(vt->host.user, &csi);
    vt->state = DTM_VT_GROUND;
}

static void osc_dispatch(DtmVt *vt)
{
    if (vt->host.osc && !vt->osc_overflow)
        vt->host.osc(vt->host.user, vt->osc, vt->osc_len);
    vt->osc_len = 0;
    vt->osc_overflow = false;
    vt->state = DTM_VT_GROUND;
}

static void osc_append(DtmVt *vt, uint8_t b)
{
    if (vt->osc_len < sizeof(vt->osc) - 1) {
        vt->osc[vt->osc_len++] = (char)b;
        vt->osc[vt->osc_len] = '\0';
    } else {
        vt->osc_overflow = true;
    }
}

static void execute(DtmVt *vt, uint8_t b)
{
    if (vt->host.execute)
        vt->host.execute(vt->host.user, b);
}

static void print_cp(DtmVt *vt, uint32_t cp)
{
    if (vt->host.print)
        vt->host.print(vt->host.user, cp);
}

static void utf8_reset(DtmVt *vt)
{
    vt->u8_cp = 0;
    vt->u8_need = 0;
    vt->u8_have = 0;
}

static void ground_byte(DtmVt *vt, uint8_t b)
{
    if (vt->u8_need > 0) {
        if (b >= 0x80 && b <= 0xBF) {
            vt->u8_cp = (vt->u8_cp << 6) | (b & 0x3Fu);
            vt->u8_have++;
            if (vt->u8_have == vt->u8_need) {
                uint32_t cp = vt->u8_cp;
                int need = vt->u8_need;
                uint32_t minimum = need == 1 ? 0x80u :
                                   need == 2 ? 0x800u : 0x10000u;
                bool ok = true;
                if (cp < minimum || cp > 0x10FFFF ||
                    (cp >= 0xD800 && cp <= 0xDFFF))
                    ok = false;
                utf8_reset(vt);
                print_cp(vt, ok ? cp : 0xFFFDu);
                return;
            }
            return;
        }
        utf8_reset(vt);
        print_cp(vt, 0xFFFDu);
        /* fall through and reprocess b as ground byte */
    }

    if (b == 0x1B) {
        utf8_reset(vt);
        vt->state = DTM_VT_ESC;
        return;
    }

    if (b < 0x80) {
        if (b < 0x20 || b == 0x7F)
            execute(vt, b);
        else
            print_cp(vt, b);
        return;
    }

    if (b >= 0xC2 && b <= 0xDF) {
        vt->u8_cp = b & 0x1Fu;
        vt->u8_need = 1;
        vt->u8_have = 0;
    } else if (b >= 0xE0 && b <= 0xEF) {
        vt->u8_cp = b & 0x0Fu;
        vt->u8_need = 2;
        vt->u8_have = 0;
    } else if (b >= 0xF0 && b <= 0xF4) {
        vt->u8_cp = b & 0x07u;
        vt->u8_need = 3;
        vt->u8_have = 0;
    } else {
        print_cp(vt, 0xFFFDu);
    }
}

static void esc_dispatch(DtmVt *vt, uint8_t final)
{
    if (vt->host.esc)
        vt->host.esc(vt->host.user, final, vt->inter);
    vt->state = DTM_VT_GROUND;
}

static void feed_byte(DtmVt *vt, uint8_t b)
{
    switch (vt->state) {
    case DTM_VT_GROUND:
        ground_byte(vt, b);
        break;

    case DTM_VT_ESC:
        if (b == 0x1B) {
            utf8_reset(vt);
            break;
        }
        if (b < 0x20) {
            execute(vt, b);
            break;
        }
        if (b == 0x7F)
            break;
        if (b == '[') {
            csi_reset(vt);
            vt->state = DTM_VT_CSI_ENTRY;
        } else if (b == ']') {
            vt->osc_len = 0;
            vt->osc_overflow = false;
            vt->osc[0] = '\0';
            vt->state = DTM_VT_OSC;
        } else if (b == 'P' || b == 'X' || b == '^' || b == '_') {
            vt->state = DTM_VT_IGNORE;
        } else if (b >= 0x20 && b <= 0x2F) {
            vt->inter[0] = (char)b;
            vt->inter[1] = '\0';
            vt->ninter = 1;
            vt->state = DTM_VT_ESC_INTER;
        } else {
            vt->inter[0] = '\0';
            vt->ninter = 0;
            esc_dispatch(vt, b);
        }
        break;

    case DTM_VT_ESC_INTER:
        if (b == 0x1B) {
            vt->state = DTM_VT_ESC;
            break;
        }
        if (b < 0x20) {
            execute(vt, b);
            break;
        }
        if (b >= 0x20 && b <= 0x2F) {
            if (vt->ninter < 3) {
                vt->inter[vt->ninter++] = (char)b;
                vt->inter[vt->ninter] = '\0';
            }
            break;
        }
        if (b >= 0x30 && b <= 0x7E) {
            esc_dispatch(vt, b);
            break;
        }
        break;

    case DTM_VT_CSI_ENTRY:
    case DTM_VT_CSI_PARAM: {
        if (b == 0x1B) {
            vt->state = DTM_VT_ESC;
            break;
        }
        if (b < 0x20) {
            if (b == 0x18 || b == 0x1A) {
                vt->state = DTM_VT_GROUND;
            } else {
                execute(vt, b);
            }
            break;
        }
        if (b == 0x7F)
            break;
        if (b >= '0' && b <= '9') {
            vt->cur = vt->cur * 10 + (b - '0');
            if (vt->cur > 999999)
                vt->cur = 999999;
            vt->cur_set = true;
            vt->state = DTM_VT_CSI_PARAM;
            break;
        }
        if (b == ';' || b == ':') {
            csi_push(vt);
            vt->state = DTM_VT_CSI_PARAM;
            break;
        }
        if (vt->state == DTM_VT_CSI_ENTRY && vt->nparams == 0 &&
            (b == '?' || b == '<' || b == '>' || b == '=')) {
            vt->priv = (char)b;
            vt->state = DTM_VT_CSI_PARAM;
            break;
        }
        if (b >= 0x20 && b <= 0x2F) {
            if (vt->ninter < 3) {
                vt->inter[vt->ninter++] = (char)b;
                vt->inter[vt->ninter] = '\0';
            }
            vt->state = DTM_VT_CSI_INTER;
            break;
        }
        if (b >= 0x40 && b <= 0x7E) {
            csi_dispatch(vt, (char)b);
            break;
        }
        vt->state = DTM_VT_CSI_IGNORE;
        break;
    }

    case DTM_VT_CSI_INTER:
        if (b == 0x1B) {
            vt->state = DTM_VT_ESC;
            break;
        }
        if (b < 0x20) {
            if (b == 0x18 || b == 0x1A)
                vt->state = DTM_VT_GROUND;
            else
                execute(vt, b);
            break;
        }
        if (b >= 0x20 && b <= 0x2F) {
            if (vt->ninter < 3) {
                vt->inter[vt->ninter++] = (char)b;
                vt->inter[vt->ninter] = '\0';
            }
            break;
        }
        if (b >= 0x40 && b <= 0x7E) {
            csi_dispatch(vt, (char)b);
            break;
        }
        vt->state = DTM_VT_CSI_IGNORE;
        break;

    case DTM_VT_CSI_IGNORE:
        if (b == 0x1B)
            vt->state = DTM_VT_ESC;
        else if (b >= 0x40 && b <= 0x7E)
            vt->state = DTM_VT_GROUND;
        break;

    case DTM_VT_OSC:
        if (b == 0x07) {
            osc_dispatch(vt);
        } else if (b == 0x1B) {
            vt->state = DTM_VT_OSC_ESC;
        } else {
            osc_append(vt, b);
        }
        break;

    case DTM_VT_OSC_ESC:
        if (b == '\\') {
            osc_dispatch(vt);
        } else {
            osc_append(vt, 0x1B);
            vt->state = DTM_VT_OSC;
            feed_byte(vt, b);
        }
        break;

    case DTM_VT_IGNORE:
        if (b == 0x1B)
            vt->state = DTM_VT_IGNORE_ESC;
        break;

    case DTM_VT_IGNORE_ESC:
        if (b == '\\')
            vt->state = DTM_VT_GROUND;
        else if (b != 0x1B)
            vt->state = DTM_VT_IGNORE;
        break;
    }
}

void dtm_vt_init(DtmVt *vt, DtmVtHost host)
{
    memset(vt, 0, sizeof *vt);
    vt->host = host;
    vt->state = DTM_VT_GROUND;
}

void dtm_vt_reset(DtmVt *vt)
{
    DtmVtHost host = vt->host;
    memset(vt, 0, sizeof *vt);
    vt->host = host;
    vt->state = DTM_VT_GROUND;
}

void dtm_vt_feed(DtmVt *vt, const uint8_t *data, size_t n)
{
    for (size_t i = 0; i < n; i++)
        feed_byte(vt, data[i]);
}
