/* camera_desc.h - the descriptors of a simulated UVC camera, shaped like
 * the VAIO's (Chicony 04F2:B172): YUY2 640x480 and 160x120, MJPEG
 * 320x240, streaming settings of 512 and 3072 bytes. build() fills d[0..n). */
#ifndef CAMERA_DESC_H
#define CAMERA_DESC_H
#include <string.h>

static unsigned char d[1024];
static unsigned n;

static void b(const unsigned char *p, unsigned len) { memcpy(d + n, p, len); n += len; }
static void u16(unsigned char *p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); }
static void u32(unsigned char *p, unsigned long v) { u16(p, v & 0xFFFF); u16(p + 2, (unsigned)(v >> 16)); }

static void frame(unsigned char subtype, unsigned char index, unsigned w, unsigned h, unsigned long interval)
{
    unsigned char f[30];
    memset(f, 0, sizeof(f));
    f[0] = 30; f[1] = 0x24; f[2] = subtype; f[3] = index;
    u16(f + 5, w);
    u16(f + 7, h);
    u32(f + 17, (unsigned long)w * h * 2);
    u32(f + 21, interval);
    f[25] = 1;                                  /* one discrete interval */
    u32(f + 26, interval);
    b(f, 30);
}

/* a camera shaped like common UVC 1.0 webcams */
static void build(void)
{
    static const unsigned char dev[18] = { 18, 1, 0x00, 0x02, 0xEF, 0x02, 0x01, 64, 0xF2, 0x04, 0x72, 0xB1, 0x01, 0x00, 1, 2, 0, 1 };
    static const unsigned char iad[8] = { 8, 0x0B, 0, 2, 0x0E, 0x03, 0, 2 };
    static const unsigned char vc_if[9] = { 9, 4, 0, 0, 1, 0x0E, 1, 0, 2 };
    static const unsigned char vc_hdr[13] = { 13, 0x24, 0x01, 0x00, 0x01, 0x4D, 0, 0x80, 0x8D, 0x5B, 0x00, 1, 1 };
    static const unsigned char it[18] = { 18, 0x24, 0x02, 1, 0x01, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 3, 4, 0, 0 };
    static const unsigned char pu[11] = { 11, 0x24, 0x05, 2, 1, 0, 0, 2, 0x3F, 0x05, 0 };   /* the VAIO's */
    static const unsigned char vs_if0[9] = { 9, 4, 1, 0, 0, 0x0E, 2, 0, 0 };
    static const unsigned char vs_hdr[15] = { 15, 0x24, 0x01, 2, 0, 0, 0x81, 0, 3, 0, 0, 0, 1, 0, 0 };
    static const unsigned char yuy2[27] = { 27, 0x24, 0x04, 1, 2,
        'Y', 'U', 'Y', '2', 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71,
        16, 1, 0, 0, 0, 0 };
    static const unsigned char mjpg[11] = { 11, 0x24, 0x06, 2, 1, 1, 1, 0, 0, 0, 0 };
    static const unsigned char vs_if1[9] = { 9, 4, 1, 1, 1, 0x0E, 2, 0, 0 };
    static const unsigned char ep1[7] = { 7, 5, 0x81, 0x05, 0x00, 0x02, 1 };    /* 512 bytes */
    static const unsigned char vs_if2[9] = { 9, 4, 1, 2, 1, 0x0E, 2, 0, 0 };
    static const unsigned char ep2[7] = { 7, 5, 0x81, 0x05, 0x00, 0x14, 1 };    /* 1024 x 3 = 3072 */
    unsigned char cfg[9] = { 9, 2, 0, 0, 2, 1, 0, 0x80, 250 };
    unsigned start;
    n = 0;
    b(dev, 18);
    start = n;
    b(cfg, 9);
    b(iad, 8);
    b(vc_if, 9);
    b(vc_hdr, 13);
    b(it, 18);
    b(pu, 11);
    b(vs_if0, 9);
    b(vs_hdr, 15);
    b(yuy2, 27);
    frame(0x05, 1, 640, 480, 333333);
    frame(0x05, 2, 160, 120, 333333);
    b(mjpg, 11);
    frame(0x07, 1, 320, 240, 333333);
    b(vs_if1, 9);
    b(ep1, 7);
    b(vs_if2, 9);
    b(ep2, 7);
    u16(d + start + 2, n - start);
}

#endif
