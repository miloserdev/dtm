#include "fb_convert.h"
#include <stdio.h>

static int failures;

#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                    \
        }                                                                  \
    } while (0)

int main(void)
{
    struct fb_bitfield r565 = {11, 5, 0}, g565 = {5, 6, 0}, b565 = {0, 5, 0};
    struct fb_bitfield none = {0, 0, 0};
    CHECK(fb_convert_pixel(0xFF0000, 16, &r565, &g565, &b565, &none) ==
          0xF800);
    CHECK(fb_convert_pixel(0x00FF00, 16, &r565, &g565, &b565, &none) ==
          0x07E0);
    CHECK(fb_convert_pixel(0x0000FF, 16, &r565, &g565, &b565, &none) ==
          0x001F);

    struct fb_bitfield r8 = {16, 8, 0}, g8 = {8, 8, 0}, b8 = {0, 8, 0};
    CHECK(fb_convert_pixel(0x112233, 24, &r8, &g8, &b8, &none) == 0x112233);
    struct fb_bitfield r8s = {0, 8, 0}, b8s = {16, 8, 0};
    CHECK(fb_convert_pixel(0x112233, 24, &r8s, &g8, &b8s, &none) == 0x332211);

    struct fb_bitfield a8 = {24, 8, 0};
    CHECK(fb_convert_pixel(0x112233, 32, &r8, &g8, &b8, &a8) == 0xFF112233);
    CHECK(fb_convert_pixel(0x112233, 32, &r8, &g8, &b8, &none) == 0x00112233);

    if (failures) {
        fprintf(stderr, "%d test(s) failed\n", failures);
        return 1;
    }
    printf("all fb convert tests passed\n");
    return 0;
}
