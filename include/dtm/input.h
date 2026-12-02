#ifndef DTM_INPUT_H
#define DTM_INPUT_H

#include "dtm/common.h"

enum {
    DTM_MOD_SHIFT = 1u << 0,
    DTM_MOD_CTRL = 1u << 1,
    DTM_MOD_ALT = 1u << 2,
    DTM_MOD_SUPER = 1u << 3,
};

typedef enum {
    DTM_INPUT_KEY = 0,
    DTM_INPUT_TEXT,
    DTM_INPUT_MOUSE_MOVE,
    DTM_INPUT_MOUSE_BUTTON,
    DTM_INPUT_MOUSE_WHEEL,
    DTM_INPUT_RESIZE,
    DTM_INPUT_QUIT,
} DtmInputType;

typedef struct {
    DtmInputType type;
    uint32_t key;        /* XKB keysym for DTM_INPUT_KEY */
    uint8_t mods;        /* DTM_MOD_* */
    bool pressed;
    bool repeat;
    char text[64];       /* UTF-8 for DTM_INPUT_TEXT */
    int x, y;            /* window pixels */
    int button;          /* 1 left, 2 middle, 3 right */
    int clicks;          /* multi-click count */
    float wheel_x, wheel_y;
    int width, height;   /* DTM_INPUT_RESIZE */
} DtmInputEvent;

#endif
