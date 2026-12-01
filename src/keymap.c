#include "cterm/keymap.h"

#include <stdio.h>
#include <xkbcommon/xkbcommon-keysyms.h>

typedef struct {
    uint32_t sym;
    const char *key;
    const char *code;
    int vk;
} KeyMap;

static const KeyMap k_keymap[] = {
    {XKB_KEY_Return, "Enter", "Enter", 13},
    {XKB_KEY_KP_Enter, "Enter", "NumpadEnter", 13},
    {XKB_KEY_Escape, "Escape", "Escape", 27},
    {XKB_KEY_BackSpace, "Backspace", "Backspace", 8},
    {XKB_KEY_Tab, "Tab", "Tab", 9},
    {XKB_KEY_space, " ", "Space", 32},
    {XKB_KEY_Left, "ArrowLeft", "ArrowLeft", 37},
    {XKB_KEY_Right, "ArrowRight", "ArrowRight", 39},
    {XKB_KEY_Up, "ArrowUp", "ArrowUp", 38},
    {XKB_KEY_Down, "ArrowDown", "ArrowDown", 40},
    {XKB_KEY_Home, "Home", "Home", 36},
    {XKB_KEY_End, "End", "End", 35},
    {XKB_KEY_Prior, "PageUp", "PageUp", 33},
    {XKB_KEY_Next, "PageDown", "PageDown", 34},
    {XKB_KEY_Insert, "Insert", "Insert", 45},
    {XKB_KEY_Delete, "Delete", "Delete", 46},
    {XKB_KEY_F1, "F1", "F1", 112},
    {XKB_KEY_F2, "F2", "F2", 113},
    {XKB_KEY_F3, "F3", "F3", 114},
    {XKB_KEY_F4, "F4", "F4", 115},
    {XKB_KEY_F5, "F5", "F5", 116},
    {XKB_KEY_F6, "F6", "F6", 117},
    {XKB_KEY_F7, "F7", "F7", 118},
    {XKB_KEY_F8, "F8", "F8", 119},
    {XKB_KEY_F9, "F9", "F9", 120},
    {XKB_KEY_F10, "F10", "F10", 121},
    {XKB_KEY_F11, "F11", "F11", 122},
    {XKB_KEY_F12, "F12", "F12", 123},
};

static const char *punct_code(uint32_t sym)
{
    switch (sym) {
    case '!': return "Digit1";
    case '@': return "Digit2";
    case '#': return "Digit3";
    case '$': return "Digit4";
    case '%': return "Digit5";
    case '^': return "Digit6";
    case '&': return "Digit7";
    case '*': return "Digit8";
    case '(': return "Digit9";
    case ')': return "Digit0";
    case '-': case '_': return "Minus";
    case '=': case '+': return "Equal";
    case '[': case '{': return "BracketLeft";
    case ']': case '}': return "BracketRight";
    case '\\': case '|': return "Backslash";
    case ';': case ':': return "Semicolon";
    case '\'': case '"': return "Quote";
    case '`': case '~': return "Backquote";
    case ',': case '<': return "Comma";
    case '.': case '>': return "Period";
    case '/': case '?': return "Slash";
    default: return NULL;
    }
}

void ct_keymap_lookup(uint32_t sym, char *key, size_t key_sz, char *code,
                     size_t code_sz, int *vk)
{
    key[0] = '\0';
    code[0] = '\0';
    *vk = 0;
    for (size_t i = 0; i < sizeof k_keymap / sizeof k_keymap[0]; i++) {
        if (k_keymap[i].sym == sym) {
            snprintf(key, key_sz, "%s", k_keymap[i].key);
            snprintf(code, code_sz, "%s", k_keymap[i].code);
            *vk = k_keymap[i].vk;
            return;
        }
    }
    if (sym >= 'a' && sym <= 'z') {
        snprintf(key, key_sz, "%c", (char)sym);
        snprintf(code, code_sz, "Key%c", (char)(sym - 'a' + 'A'));
        *vk = (int)sym;
    } else if (sym >= 'A' && sym <= 'Z') {
        snprintf(key, key_sz, "%c", (char)sym);
        snprintf(code, code_sz, "Key%c", (char)sym);
        *vk = (int)sym;
    } else if (sym >= '0' && sym <= '9') {
        snprintf(key, key_sz, "%c", (char)sym);
        snprintf(code, code_sz, "Digit%c", (char)sym);
        *vk = (int)sym;
    } else if (sym >= 0x20 && sym <= 0x7e) {
        snprintf(key, key_sz, "%c", (char)sym);
        const char *pc = punct_code(sym);
        if (pc)
            snprintf(code, code_sz, "%s", pc);
        *vk = (int)sym;
    } else if (sym >= 0xa0) {
        uint8_t utf[8];
        int n = 0;
        if (sym < 0x800) {
            utf[n++] = (uint8_t)(0xC0 | (sym >> 6));
            utf[n++] = (uint8_t)(0x80 | (sym & 0x3F));
        } else if (sym < 0x10000) {
            utf[n++] = (uint8_t)(0xE0 | (sym >> 12));
            utf[n++] = (uint8_t)(0x80 | ((sym >> 6) & 0x3F));
            utf[n++] = (uint8_t)(0x80 | (sym & 0x3F));
        } else {
            utf[n++] = (uint8_t)(0xF0 | (sym >> 18));
            utf[n++] = (uint8_t)(0x80 | ((sym >> 12) & 0x3F));
            utf[n++] = (uint8_t)(0x80 | ((sym >> 6) & 0x3F));
            utf[n++] = (uint8_t)(0x80 | (sym & 0x3F));
        }
        utf[n] = '\0';
        snprintf(key, key_sz, "%s", (const char *)utf);
    }
}

