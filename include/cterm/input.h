#ifndef CTERM_INPUT_H
#define CTERM_INPUT_H

#include "cterm/common.h"

enum {
    CT_MOD_SHIFT = 1u << 0,
    CT_MOD_CTRL = 1u << 1,
    CT_MOD_ALT = 1u << 2,
    CT_MOD_SUPER = 1u << 3,
};

typedef enum {
    CT_INPUT_KEY = 0,
    CT_INPUT_TEXT,
    CT_INPUT_MOUSE_MOVE,
    CT_INPUT_MOUSE_BUTTON,
    CT_INPUT_MOUSE_WHEEL,
    CT_INPUT_RESIZE,
    CT_INPUT_QUIT,
} CtInputType;

typedef struct {
    CtInputType type;
    uint32_t key;        /* XKB keysym for CT_INPUT_KEY */
    uint8_t mods;        /* CT_MOD_* */
    bool pressed;
    bool repeat;
    char text[64];       /* UTF-8 for CT_INPUT_TEXT */
    int x, y;            /* window pixels */
    int button;          /* 1 left, 2 middle, 3 right */
    int clicks;          /* multi-click count */
    float wheel_x, wheel_y;
    int width, height;   /* CT_INPUT_RESIZE */
} CtInputEvent;

#endif
