/* yuy2.c - pictures from YUY2 frames: the formats the driver delivers and
 * a BMP file image. Integer only: runs in the
 * driver. Nothing here knows the camera (host-tested). */
#include "yuy2.h"

static void zero(void *d, unsigned long n)
{
    unsigned char *p = d;
    while (n--)
        *p++ = 0;
}
static void put16(unsigned char *p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); }
static void put32(unsigned char *p, unsigned long v)
{
    put16(p, (unsigned)(v & 0xFFFF));
    put16(p + 2, (unsigned)(v >> 16));
}

unsigned long yuy2_bmp_size(unsigned w, unsigned h)
{
    return 54 + (unsigned long)((w * 3 + 3) & ~3u) * h;
}

static unsigned char clamp(long v)
{
    return (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v);
}

unsigned long yuy2_rgb24_size(unsigned w, unsigned h)
{
    return (unsigned long)((w * 3 + 3) & ~3u) * h;
}

void yuy2_to_rgb24(const unsigned char *s, unsigned w, unsigned h, unsigned char *o)
{
    unsigned long row = (w * 3 + 3) & ~3u;
    unsigned x, y;
    for (y = 0; y < h; y++) {
        const unsigned char *in = s + (unsigned long)y * w * 2;
        unsigned char *out = o + (unsigned long)(h - 1 - y) * row;      /* DIB rows: bottom up */
        for (x = 0; x < w; x += 2) {
            long u = (long)in[1] - 128, v = (long)in[3] - 128;
            int k;
            for (k = 0; k < 2 && x + k < w; k++) {
                long yy = (long)in[k * 2];
                /* BT.601: R = Y + 1.402 V, G = Y - 0.344 U - 0.714 V, B = Y + 1.772 U */
                out[0] = clamp(yy + (1815 * u) / 1024);
                out[1] = clamp(yy - (352 * u + 731 * v) / 1024);
                out[2] = clamp(yy + (1436 * v) / 1024);
                out += 3;
            }
            in += 4;
        }
        for (x = w * 3; x < row; x++)
            *out++ = 0;
    }
}

unsigned long yuy2_i420_size(unsigned w, unsigned h)
{
    return (unsigned long)w * h + 2ul * ((w + 1) / 2) * ((h + 1) / 2);
}

void yuy2_to_i420(const unsigned char *s, unsigned w, unsigned h, unsigned char *o)
{
    unsigned cw = (w + 1) / 2, ch = (h + 1) / 2, x, y;
    unsigned char *py = o, *pu = o + (unsigned long)w * h, *pv = pu + (unsigned long)cw * ch;
    for (y = 0; y < h; y++) {
        const unsigned char *in = s + (unsigned long)y * w * 2;
        for (x = 0; x < w; x++)
            *py++ = in[x * 2];
    }
    for (y = 0; y < ch; y++) {
        const unsigned char *a = s + (unsigned long)(2 * y) * w * 2;
        const unsigned char *b = 2 * y + 1 < h ? a + (unsigned long)w * 2 : a;    /* average two rows */
        for (x = 0; x < cw; x++) {
            *pu++ = (unsigned char)((a[x * 4 + 1] + b[x * 4 + 1] + 1) / 2);
            *pv++ = (unsigned char)((a[x * 4 + 3] + b[x * 4 + 3] + 1) / 2);
        }
    }
}

unsigned long yuy2_to_bmp(const unsigned char *s, unsigned w, unsigned h, unsigned char *o)
{
    unsigned long size = yuy2_bmp_size(w, h);
    zero(o, 54);
    o[0] = 'B';
    o[1] = 'M';
    put32(o + 2, size);
    put32(o + 10, 54);
    put32(o + 14, 40);
    put32(o + 18, w);
    put32(o + 22, h);
    put16(o + 26, 1);
    put16(o + 28, 24);
    put32(o + 34, size - 54);
    yuy2_to_rgb24(s, w, h, o + 54);
    return size;
}

