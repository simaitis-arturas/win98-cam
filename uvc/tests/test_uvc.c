/* test_uvc.c - host tests: UVC descriptor parsing, probe/commit, frame
 * assembly from isochronous payloads */
#include <stdio.h>
#include <string.h>
#include "uvc.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

#include "camera_desc.h"

static void test_parse(struct uvc_cam *c)
{
    int i;
    build();
    CHECK(uvc_parse(d, n, c) == 1);
    CHECK(c->vid == 0x04F2 && c->pid == 0xB172 && c->bcd_usb == 0x0200);
    CHECK(c->vc_iface == 0 && c->vs_iface == 1 && c->bcd_uvc == 0x0100 && c->vs_ep == 0x81);
    CHECK(c->nformats == 2 && c->format[0].kind == UVC_FMT_YUY2 && c->format[0].bpp == 16);
    CHECK(c->format[1].kind == UVC_FMT_MJPEG && c->format[1].index == 2);
    CHECK(c->nframes == 3 && c->frame[1].width == 160 && c->frame[1].height == 120);
    CHECK(c->frame[2].format_index == 2 && c->frame[0].nintervals == 1 && c->frame[0].interval[0] == 333333);
    CHECK(c->nalts == 2 && c->alt[0].alt == 1 && c->alt[0].packet == 512 && c->alt[1].packet == 3072);
    CHECK(c->pu_id == 2 && c->pu_controls == 0x053F);
    i = uvc_choose_frame(c);
    CHECK(i == 1);                              /* the smallest YUY2 frame */
    CHECK(uvc_pick_alt(c, 600) == 1 && uvc_pick_alt(c, 100) == 0 && uvc_pick_alt(c, 99999) == 1);
    CHECK(strcmp(uvc_format_name(UVC_FMT_MJPEG), "MJPEG") == 0);
}

static void test_controls(void)
{
    const struct uvc_pu_control *br = &uvc_pu_table[0], *ct = &uvc_pu_table[1];
    unsigned char raw[2] = { 0xC0, 0xFF };      /* -64 */
    int i, n = 0;
    CHECK(uvc_ctl_value(br, raw) == -64);
    CHECK(uvc_ctl_value(ct, raw) == 0xFFC0);
    uvc_ctl_raw(br, -1, raw);
    CHECK(raw[0] == 0xFF && raw[1] == 0xFF);
    uvc_ctl_raw(ct, 300, raw);
    CHECK(raw[0] == 0x2C && raw[1] == 0x01);
    for (i = 0; i < UVC_PU_CONTROLS; i++)       /* the VAIO's 0x053F: 6 picture controls + backlight */
        if (0x053Ful & (1ul << uvc_pu_table[i].bit))
            n++;
    CHECK(n == 7);
}

static void test_probe(void)
{
    struct uvc_probe p, q;
    unsigned char raw[34];
    memset(&p, 0, sizeof(p));
    p.hint = 1;
    p.format_index = 1;
    p.frame_index = 2;
    p.interval = 333333;
    p.max_frame = 38400;
    p.max_payload = 3072;
    p.clock = 48000000;
    CHECK(uvc_probe_size(0x0100) == 26 && uvc_probe_size(0x0110) == 34 && uvc_probe_size(0x0150) == 34);
    uvc_probe_pack(&p, raw, 26);
    CHECK(raw[0] == 1 && raw[2] == 1 && raw[3] == 2 && raw[4] == 0x15 && raw[5] == 0x16 && raw[6] == 0x05);
    CHECK(raw[22] == 0x00 && raw[23] == 0x0C);  /* 3072 */
    uvc_probe_unpack(raw, 26, &q);
    CHECK(q.interval == 333333 && q.max_frame == 38400 && q.max_payload == 3072 && q.clock == 0);
    uvc_probe_pack(&p, raw, 34);
    uvc_probe_unpack(raw, 34, &q);
    CHECK(q.clock == 48000000);
}

/* one 38400-byte frame in 3060-byte payloads (12-byte header) */
static int send_frame(struct uvc_asm *a, int fid, int eof, int lose_at, unsigned char fill)
{
    unsigned char pkt[3072];
    unsigned long left = 38400;
    int done = 0, k = 0;
    while (left) {
        unsigned chunk = left > 3060 ? 3060 : (unsigned)left;
        memset(pkt, 0, 12);
        pkt[0] = 12;
        pkt[1] = (unsigned char)(fid | ((eof && left == chunk) ? 2 : 0));
        memset(pkt + 12, fill, chunk);
        if (k++ == lose_at)
            uvc_asm_lost(a);
        else
            done += uvc_asm_feed(a, pkt, 12 + chunk);
        left -= chunk;
    }
    return done;
}

static void test_asm(void)
{
    static unsigned char b0[65536], b1[65536];
    struct uvc_asm a;
    unsigned char empty[2] = { 2, 0 };

    uvc_asm_init(&a, b0, b1, sizeof(b0), 38400);
    /* frames with EOF */
    CHECK(send_frame(&a, 0, 1, -1, 0x11) == 1 && a.done_ok && a.done_len == 38400 && a.buf[a.done][100] == 0x11);
    CHECK(send_frame(&a, 1, 1, -1, 0x22) == 1 && a.done_ok && a.buf[a.done][0] == 0x22);
    /* a lost packet: the frame is finished but bad */
    CHECK(send_frame(&a, 0, 1, 3, 0x33) == 1 && !a.done_ok);
    /* frames without EOF: each ends when the frame ID toggles */
    CHECK(send_frame(&a, 1, 0, -1, 0x44) == 0);
    CHECK(send_frame(&a, 0, 0, -1, 0x55) == 1 && a.done_ok && a.buf[a.done][5] == 0x44);
    {
        unsigned char toggle[2] = { 2, 1 };     /* header only, frame ID 1 */
        CHECK(uvc_asm_feed(&a, toggle, 2) == 1 && a.done_ok && a.buf[a.done][5] == 0x55);
    }
    CHECK(a.frames == 5 && a.good == 4 && a.bad == 1);
    /* broken header */
    CHECK(uvc_asm_feed(&a, empty, 1) == 0 && a.bad_headers == 1);
}

int main(void)
{
    static struct uvc_cam c;
    test_parse(&c);
    test_controls();
    test_probe();
    test_asm();
    if (fails) {
        printf("%d FAILED\n", fails);
        return 1;
    }
    printf("uvc tests: ok\n");
    return 0;
}
