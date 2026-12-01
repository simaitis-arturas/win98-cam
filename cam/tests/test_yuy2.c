/* test_yuy2.c - host tests: YUY2 -> BMP, RGB24 and I420 */
#include <stdio.h>
#include <string.h>
#include "yuy2.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static void test_bmp(void)
{
    static unsigned char out[54 + 12 * 2];
    unsigned char yuy2[4 * 2 * 2];
    int i;
    for (i = 0; i < 16; i += 4) {               /* grey: Y 128, U = V = 128 */
        yuy2[i] = 128; yuy2[i + 1] = 128; yuy2[i + 2] = 128; yuy2[i + 3] = 128;
    }
    yuy2[0] = 255;                              /* top-left pixel white */
    CHECK(yuy2_bmp_size(4, 2) == 54 + 12 * 2);
    CHECK(yuy2_to_bmp(yuy2, 4, 2, out) == 54 + 24);
    CHECK(out[0] == 'B' && out[1] == 'M' && out[10] == 54 && out[18] == 4 && out[22] == 2 && out[28] == 24);
    /* top-left pixel is in the last row of the file (bottom-up) */
    CHECK(out[54 + 12] == 255 && out[54 + 13] == 255 && out[54 + 14] == 255);
    CHECK(out[54 + 15] == 128 && out[54 + 16] == 128 && out[54 + 17] == 128);
    {   /* pure red-ish: V high */
        unsigned char red[4] = { 76, 85, 76, 255 };
        static unsigned char o2[54 + 8];
        yuy2_to_bmp(red, 2, 1, o2);
        CHECK(o2[54 + 2] > 240 && o2[54 + 1] < 30 && o2[54 + 0] < 30);
    }
}

static void test_convert(void)
{
    /* 4x2 YUY2: row 0 grey (Y 100, U=V 128), row 1 brighter (Y 200) with a blue tint */
    static const unsigned char yuy2[16] = {
        100, 128, 100, 128, 100, 128, 100, 128,
        200, 200, 200, 128, 200, 200, 200, 128 };
    unsigned char rgb[32], i420[16];
    CHECK(yuy2_rgb24_size(4, 2) == 24 && yuy2_rgb24_size(3, 2) == 24 && yuy2_rgb24_size(176, 144) == 176 * 144 * 3);
    CHECK(yuy2_i420_size(4, 2) == 12 && yuy2_i420_size(176, 144) == 176 * 144 * 3 / 2);
    memset(rgb, 0xEE, sizeof(rgb));
    yuy2_to_rgb24(yuy2, 4, 2, rgb);
    /* bottom-up: the first DIB row is the camera's last row (bright, blue tint: B > R) */
    CHECK(rgb[0] > rgb[2] && rgb[0] > 200);
    CHECK(rgb[12] == 100 && rgb[13] == 100 && rgb[14] == 100);     /* second DIB row = grey row 0 */
    CHECK(rgb[24] == 0xEE);                                        /* nothing past the image */
    yuy2_to_i420(yuy2, 4, 2, i420);
    CHECK(i420[0] == 100 && i420[3] == 100 && i420[4] == 200 && i420[7] == 200);   /* Y plane */
    CHECK(i420[8] == 164 && i420[9] == 164);                       /* U: (128 + 200) / 2 */
    CHECK(i420[10] == 128 && i420[11] == 128);                     /* V */
}

int main(void)
{
    test_bmp();
    test_convert();
    if (fails) {
        printf("%d FAILED\n", fails);
        return 1;
    }
    printf("yuy2 tests: ok\n");
    return 0;
}
