/* test_cam.c - host tests: the UVC camera type (uvc_cam.c) against a
 * simulated camera behind a stand-in for win98/usb98.h: sizes and controls,
 * probe / commit and the setting it picks, frames from isochronous
 * packets, controls, stopping, and the ways starting can fail. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cam.h"
#include "usb98.h"
#include "uvc.h"
#include "camera_desc.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* ---------------------------------------------------- the simulated camera */

struct usb98 {
    int no_desc;
    int fail_commit, fail_iso, fail_hue;
    unsigned char probe[48];        /* what the camera holds for PROBE */
    unsigned char commit[48];
    int commits;
    long pu_cur[16];                /* by selector */
    int pu_sets;
    unsigned last_iface, last_alt, alt_calls;
    void (*packet)(void *, const unsigned char *, unsigned long);
    void (*lost)(void *);
    void *ctx;
    int streaming, stops;
};

static struct usb98 U;

const unsigned char *usb_desc(struct usb98 *u, unsigned long *len)
{
    *len = n;
    return u->no_desc ? 0 : d;
}

static void le(unsigned char *p, long v, unsigned size)
{
    unsigned i;
    for (i = 0; i < size; i++)
        p[i] = (unsigned char)((unsigned long)v >> (8 * i));
}

long usb_class_request(struct usb98 *u, int in, unsigned char req, unsigned short value, unsigned short index,
                       unsigned char *data, unsigned long len, unsigned long *got)
{
    unsigned sel = value >> 8;
    (void)in;                                       /* the request code says it */
    if (got)
        *got = 0;
    if (index == 1) {                               /* the streaming interface */
        if (sel == UVC_VS_PROBE && req == UVC_SET_CUR) {
            memcpy(u->probe, data, len);
            le(u->probe + 18, 38400, 4);            /* dwMaxVideoFrameSize */
            le(u->probe + 22, 3000, 4);             /* dwMaxPayloadTransferSize */
            return CAM_OK;
        }
        if (sel == UVC_VS_PROBE && req == UVC_GET_CUR) {
            memcpy(data, u->probe, len);
            *got = len;
            return CAM_OK;
        }
        if (sel == UVC_VS_COMMIT && req == UVC_SET_CUR) {
            if (u->fail_commit)
                return CAM_EFAIL;
            memcpy(u->commit, data, len);
            u->commits++;
            return CAM_OK;
        }
        return CAM_EINVAL;
    }
    if (index == ((2 << 8) | 0)) {                  /* the processing unit (2) on interface 0 */
        long v;
        if (sel == 0x06 && u->fail_hue)
            return CAM_EFAIL;
        switch (req) {
        case UVC_GET_MIN: v = sel == 0x02 ? -64 : 0; break;
        case UVC_GET_MAX: v = sel == 0x02 ? 64 : 100; break;
        case UVC_GET_DEF: v = sel == 0x02 ? 0 : 50; break;
        case UVC_GET_RES: v = sel == 0x03 ? 0 : 1; break;      /* contrast: no step given */
        case UVC_GET_CUR: v = u->pu_cur[sel]; break;
        case UVC_SET_CUR:
            u->pu_cur[sel] = (long)(short)(data[0] | data[1] << 8);
            u->pu_sets++;
            return CAM_OK;
        default: return CAM_EINVAL;
        }
        le(data, v, len);
        *got = len;
        return CAM_OK;
    }
    return CAM_EINVAL;
}

long usb_set_alt(struct usb98 *u, unsigned iface, unsigned alt, unsigned long *packet)
{
    u->last_iface = iface;
    u->last_alt = alt;
    u->alt_calls++;
    *packet = alt == 1 ? 512 : alt == 2 ? 3072 : 0;
    return CAM_OK;
}

long usb_iso_start(struct usb98 *u, void (*packet)(void *, const unsigned char *, unsigned long),
                   void (*lost)(void *), void *ctx)
{
    if (u->fail_iso)
        return CAM_ENOMEM;
    u->packet = packet;
    u->lost = lost;
    u->ctx = ctx;
    u->streaming = 1;
    return CAM_OK;
}

int usb_iso_stop(struct usb98 *u)
{
    u->streaming = 0;
    u->stops++;
    return 1;
}

/* ------------------------------------------------------- the Windows side */

static int frames, allocs, frees;
static unsigned char last_frame[38400];

void cam_frame(void *owner, const unsigned char *yuy2)
{
    CHECK(owner == &U);
    memcpy(last_frame, yuy2, sizeof(last_frame));
    frames++;
}

void *os_alloc(unsigned long bytes)
{
    allocs++;
    return calloc(1, bytes);
}

void os_free(void *p)
{
    frees++;
    free(p);
}

/* -------------------------------------------------------------- the tests */

static struct cam *C;
static struct cam_info info;

static void fresh(void)
{
    memset(&U, 0, sizeof(U));
    memset(&info, 0, sizeof(info));
    free(C);
    C = calloc(1, cam_state_size);
    frames = allocs = frees = 0;
    build();
}

/* one 160x120 frame (38400 bytes) in 3060-byte payloads, lost packet k */
static void send_frame(int fid, unsigned char fill, int lose_at)
{
    unsigned char pkt[3072];
    unsigned long left = 38400;
    int k = 0;
    while (left) {
        unsigned chunk = left > 3060 ? 3060 : (unsigned)left;
        memset(pkt, 0, 12);
        pkt[0] = 12;
        pkt[1] = (unsigned char)(fid | (left == chunk ? 2 : 0));
        memset(pkt + 12, fill, chunk);
        if (k++ == lose_at)
            U.lost(U.ctx);
        else
            U.packet(U.ctx, pkt, 12 + chunk);
        left -= chunk;
    }
}

static int size_index(unsigned w, unsigned h)
{
    int i;
    for (i = 0; i < info.nsizes; i++)
        if (info.size[i].w == w && info.size[i].h == h)
            return i;
    return -1;
}

static void test_attach(void)
{
    unsigned long step = 0;
    int i, br = -1;
    fresh();
    CHECK(cam_attach(C, &U, &U, &info, &step) == CAM_OK && step == 11);
    /* the VAIO's camera keeps its name */
    CHECK(info.name_bytes == sizeof(u"Chicony USB 2.0 Camera") && info.name[0] == 'C' && info.name[8] == 'U' &&
          info.name[info.name_bytes / 2 - 1] == 0);
    /* YUY2 only: 640x480 and 160x120, not the MJPEG 320x240 */
    CHECK(info.nsizes == 2 && size_index(640, 480) >= 0 && size_index(160, 120) >= 0 && size_index(320, 240) < 0);
    CHECK(info.size[0].interval == 333333 && info.size[0].fastest == 333333);
    /* bmControls 0x053F: brightness ... gamma and backlight */
    CHECK(info.ncontrols == 7);
    for (i = 0; i < info.ncontrols; i++)
        if (info.control[i].ks_id == 0)
            br = i;
    CHECK(br >= 0 && info.control[br].min == -64 && info.control[br].max == 64 && info.control[br].def == 0 &&
          info.control[br].step == 1);
    for (i = 0; i < info.ncontrols; i++)
        if (info.control[i].ks_id == 1)
            CHECK(info.control[i].step == 1);   /* contrast's GET_RES gave 0: step 1 */

    /* a control the camera does not answer for is left out */
    fresh();
    U.fail_hue = 1;
    CHECK(cam_attach(C, &U, &U, &info, &step) == CAM_OK && info.ncontrols == 6);
    for (i = 0; i < info.ncontrols; i++)
        CHECK(info.control[i].ks_id != 2);

    /* another camera: the general name */
    fresh();
    d[8] = 0x6D;
    d[9] = 0x04;                                /* vendor 046D */
    CHECK(cam_attach(C, &U, &U, &info, &step) == CAM_OK &&
          info.name_bytes == sizeof(u"USB Video Camera") && info.name[0] == 'U');

    /* no descriptors */
    fresh();
    U.no_desc = 1;
    CHECK(cam_attach(C, &U, &U, &info, &step) == CAM_ECONFIG && step == 10);
}

static void test_stream(void)
{
    unsigned long step = 0, good, bad;
    int si;
    fresh();
    CHECK(cam_attach(C, &U, &U, &info, &step) == CAM_OK);
    si = size_index(160, 120);
    CHECK(cam_start(C, si, 333333, &step) == CAM_OK && step == 25);
    /* probe and commit for 160x120 (format 1, frame 2) */
    CHECK(U.commits == 1 && U.commit[2] == 1 && U.commit[3] == 2);
    CHECK(U.commit[4] == 0x15 && U.commit[5] == 0x16 && U.commit[6] == 0x05);     /* 333333 */
    /* 3000 bytes a packet: setting 2 (3072), not 1 (512) */
    CHECK(U.last_iface == 1 && U.last_alt == 2 && U.streaming);
    CHECK(allocs == 2);                         /* two frame buffers */
    /* starting again does nothing */
    CHECK(cam_start(C, si, 333333, &step) == CAM_OK && U.commits == 1);

    send_frame(0, 0x11, -1);
    CHECK(frames == 1 && last_frame[0] == 0x11 && last_frame[38399] == 0x11);
    send_frame(1, 0x22, 4);                     /* a lost packet: a bad frame, not delivered */
    CHECK(frames == 1);
    send_frame(0, 0x33, -1);
    CHECK(frames == 2 && last_frame[100] == 0x33);
    cam_counters(C, &good, &bad);
    CHECK(good == 2 && bad == 1);

    cam_stop(C);
    CHECK(!U.streaming && U.stops == 1 && U.last_alt == 0 && frees == 2);
    cam_stop(C);                                /* twice: nothing more */
    CHECK(U.stops == 1);
}

static void test_controls_rw(void)
{
    unsigned long step;
    long v;
    fresh();
    CHECK(cam_attach(C, &U, &U, &info, &step) == CAM_OK);
    v = -20;
    CHECK(cam_ctl(C, 1, 0, &v) == CAM_OK && U.pu_cur[0x02] == -20);    /* brightness, signed */
    v = 0;
    CHECK(cam_ctl(C, 0, 0, &v) == CAM_OK && v == -20);
    v = 1;
    CHECK(cam_ctl(C, 1, 9, &v) == CAM_EINVAL);  /* gain: this camera has none */
}

static void test_start_fails(void)
{
    unsigned long step;
    fresh();
    CHECK(cam_attach(C, &U, &U, &info, &step) == CAM_OK);
    U.fail_commit = 1;
    CHECK(cam_start(C, 0, 333333, &step) == CAM_EFAIL && step == 21 && allocs == 0);
    U.fail_commit = 0;
    U.fail_iso = 1;
    CHECK(cam_start(C, 0, 333333, &step) == CAM_ENOMEM && step == 24);
    CHECK(frees == allocs && U.last_alt == 0);  /* buffers back, bandwidth back */
    CHECK(cam_start(C, 5, 333333, &step) == CAM_EINVAL);   /* no such size */
    U.fail_iso = 0;
    CHECK(cam_start(C, 0, 333333, &step) == CAM_OK && step == 25);
    cam_stop(C);
}

int main(void)
{
    test_attach();
    test_stream();
    test_controls_rw();
    test_start_fails();
    free(C);
    if (fails) {
        printf("%d FAILED\n", fails);
        return 1;
    }
    printf("camera type tests: ok\n");
    return 0;
}
