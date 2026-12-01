/* uvc_cam.c - cam.h for USB Video Class cameras: what sizes and controls
 * the camera has, probe / commit, the bandwidth it needs, and its
 * isochronous payloads assembled into YUY2 frames. USB goes through
 * win98/usb98.h only; nothing of Windows is called here (host-tested in
 * tests/test_cam.c). Uncompressed (YUY2) cameras only. */
#include "cam.h"
#include "usb98.h"
#include "uvc.h"

struct cam {
    struct usb98 *u;
    void *owner;
    struct uvc_cam uc;
    int frame_of[CAM_MAX_SIZES];        /* cam_size index -> uc.frame[] */
    int nsizes;
    const struct uvc_pu_control *ctl[CAM_MAX_CONTROLS];
    int nctl;
    struct uvc_asm as;
    unsigned char *fbuf[2];
    int streaming;
    unsigned long good, bad;
};

const unsigned cam_state_size = sizeof(struct cam);

static void copy(void *d, const void *s, unsigned long n)
{
    unsigned char *a = d;
    const unsigned char *b = s;
    while (n--)
        *a++ = *b++;
}

/* a UVC class request to the streaming interface */
static long vs_request(struct cam *c, int in, unsigned char req, unsigned short value, unsigned char *data,
                       unsigned long len, unsigned long *got)
{
    return usb_class_request(c->u, in, req, value, (unsigned short)c->uc.vs_iface, data, len, got);
}

/* a request for one of the processing unit's controls */
static long pu_request(struct cam *c, int in, unsigned char req, const struct uvc_pu_control *k, long *v)
{
    unsigned char raw[4] = { 0 };
    unsigned long got = 0;
    long st;
    if (!in)
        uvc_ctl_raw(k, *v, raw);
    st = usb_class_request(c->u, in, req, (unsigned short)(k->selector << 8),
                           (unsigned short)((c->uc.pu_id << 8) | c->uc.vc_iface), raw, k->size, &got);
    if (!CAM_FAILED(st) && in) {
        if (got < k->size)
            return CAM_EFAIL;
        *v = uvc_ctl_value(k, raw);
    }
    return st;
}

/* the VAIO's own camera keeps the name programs have remembered */
static const unsigned short vaio_name[] = u"Chicony USB 2.0 Camera";
static const unsigned short usb_name[] = u"USB Video Camera";

cam_status cam_attach(struct cam *c, struct usb98 *u, void *owner, struct cam_info *info, unsigned long *step)
{
    const unsigned char *d;
    unsigned long len = 0;
    int i;

    c->u = u;
    c->owner = owner;
    d = usb_desc(u, &len);
    if (!d || !uvc_parse(d, (unsigned)len, &c->uc) || c->uc.vs_iface < 0 || !c->uc.nalts) {
        *step = 10;
        return CAM_ECONFIG;
    }
    *step = 11;

    if (c->uc.vid == 0x04F2 && c->uc.pid == 0xB172) {
        info->name = vaio_name;
        info->name_bytes = sizeof(vaio_name);
    } else {
        info->name = usb_name;
        info->name_bytes = sizeof(usb_name);
    }

    /* the uncompressed (YUY2) sizes */
    info->nsizes = c->nsizes = 0;
    for (i = 0; i < c->uc.nframes && c->nsizes < CAM_MAX_SIZES; i++) {
        const struct uvc_frame *f = &c->uc.frame[i];
        const struct uvc_format *fm = uvc_frame_format(&c->uc, f);
        struct cam_size *s = &info->size[c->nsizes];
        long long avg, fastest;
        int k;
        if (!fm || fm->kind != UVC_FMT_YUY2 || !f->width || !f->height || (f->width & 1))
            continue;
        avg = f->default_interval ? (long long)f->default_interval : 333333;
        fastest = avg;
        for (k = 0; k < f->nintervals; k++)
            if (f->interval[k] && (long long)f->interval[k] < fastest)
                fastest = (long long)f->interval[k];
        s->w = f->width;
        s->h = f->height;
        s->interval = avg;
        s->fastest = fastest;
        c->frame_of[c->nsizes++] = i;
    }
    info->nsizes = c->nsizes;

    /* the processing unit's picture controls, with the camera's ranges */
    info->ncontrols = c->nctl = 0;
    if (c->uc.pu_id && c->uc.vc_iface >= 0)
        for (i = 0; i < UVC_PU_CONTROLS && c->nctl < CAM_MAX_CONTROLS; i++) {
            const struct uvc_pu_control *k = &uvc_pu_table[i];
            struct cam_control *o = &info->control[c->nctl];
            long lo, hi, res, def;
            if (!(c->uc.pu_controls & (1ul << k->bit)))
                continue;
            if (CAM_FAILED(pu_request(c, 1, UVC_GET_MIN, k, &lo)) || CAM_FAILED(pu_request(c, 1, UVC_GET_MAX, k, &hi)) ||
                CAM_FAILED(pu_request(c, 1, UVC_GET_DEF, k, &def)) || lo > hi)
                continue;
            if (CAM_FAILED(pu_request(c, 1, UVC_GET_RES, k, &res)) || res <= 0)
                res = 1;
            o->ks_id = k->ks_id;
            o->min = lo;
            o->max = hi;
            o->step = res;
            o->def = def;
            c->ctl[c->nctl++] = k;
        }
    info->ncontrols = c->nctl;
    return CAM_OK;
}

cam_status cam_ctl(struct cam *c, int set, int ks_id, long *value)
{
    int i;
    for (i = 0; i < c->nctl; i++)
        if (c->ctl[i]->ks_id == ks_id)
            return pu_request(c, !set, set ? UVC_SET_CUR : UVC_GET_CUR, c->ctl[i], value);
    return CAM_EINVAL;
}

/* ------------------------------------------------------------ streaming */

static void on_packet(void *ctx, const unsigned char *p, unsigned long n)
{
    struct cam *c = ctx;
    if (!uvc_asm_feed(&c->as, p, (unsigned)n))
        return;
    if (!c->as.done_ok) {
        c->bad++;
        return;
    }
    c->good++;
    cam_frame(c->owner, c->as.buf[c->as.done]);
}

static void on_lost(void *ctx)
{
    struct cam *c = ctx;
    uvc_asm_lost(&c->as);
}

static void free_frames(struct cam *c)
{
    if (c->fbuf[0])
        os_free(c->fbuf[0]);
    if (c->fbuf[1])
        os_free(c->fbuf[1]);
    c->fbuf[0] = c->fbuf[1] = 0;
}

/* probe / commit for the chosen size, the bandwidth it needs, start */
cam_status cam_start(struct cam *c, int size, long long interval, unsigned long *step)
{
    const struct uvc_frame *fr;
    struct uvc_probe want, got;
    unsigned char raw[48];
    unsigned psize = uvc_probe_size(c->uc.bcd_uvc);
    unsigned long n = 0, cap, need, frame_bytes, packet = 0;
    long st;
    int ai;

    if (c->streaming)
        return CAM_OK;
    if (size < 0 || size >= c->nsizes)
        return CAM_EINVAL;
    fr = &c->uc.frame[c->frame_of[size]];
    frame_bytes = (unsigned long)fr->width * fr->height * 2;
    *step = 20;
    usb_set_alt(c->u, (unsigned)c->uc.vs_iface, 0, &packet);
    for (ai = 0; ai < (int)sizeof(want); ai++)
        ((unsigned char *)&want)[ai] = 0;
    want.hint = 1;                              /* keep the frame interval */
    want.format_index = fr->format_index;
    want.frame_index = fr->frame_index;
    want.interval = (unsigned long)interval;
    uvc_probe_pack(&want, raw, psize);
    st = vs_request(c, 0, UVC_SET_CUR, UVC_VS_PROBE << 8, raw, psize, 0);
    if (!CAM_FAILED(st))
        st = vs_request(c, 1, UVC_GET_CUR, UVC_VS_PROBE << 8, raw, psize, &n);
    if (!CAM_FAILED(st) && n >= 26)
        uvc_probe_unpack(raw, (unsigned)n, &got);
    else
        copy(&got, &want, sizeof(got));
    uvc_probe_pack(&got, raw, psize);
    st = vs_request(c, 0, UVC_SET_CUR, UVC_VS_COMMIT << 8, raw, psize, 0);
    if (CAM_FAILED(st)) {
        *step = 21;
        return st;
    }
    need = got.max_payload ? got.max_payload : 1024;
    ai = uvc_pick_alt(&c->uc, need);
    if (ai < 0) {
        *step = 22;
        return CAM_ECONFIG;
    }
    st = usb_set_alt(c->u, (unsigned)c->uc.vs_iface, c->uc.alt[ai].alt, &packet);
    if (CAM_FAILED(st) || !packet) {
        *step = 23;                             /* not enough USB bandwidth? */
        return CAM_FAILED(st) ? st : CAM_ECONFIG;
    }
    cap = got.max_frame > fr->max_size ? got.max_frame : fr->max_size;
    if (cap < frame_bytes)
        cap = frame_bytes;
    cap += 4096;
    c->fbuf[0] = os_alloc(cap);
    c->fbuf[1] = os_alloc(cap);
    st = CAM_ENOMEM;
    if (c->fbuf[0] && c->fbuf[1]) {
        uvc_asm_init(&c->as, c->fbuf[0], c->fbuf[1], cap, frame_bytes);
        st = usb_iso_start(c->u, on_packet, on_lost, c);
    }
    if (CAM_FAILED(st)) {
        free_frames(c);
        usb_set_alt(c->u, (unsigned)c->uc.vs_iface, 0, &packet);
        *step = 24;
        return st;
    }
    c->streaming = 1;
    *step = 25;
    return CAM_OK;
}

void cam_stop(struct cam *c)
{
    unsigned long packet;
    if (!c->streaming)
        return;
    if (usb_iso_stop(c->u))
        free_frames(c);
    usb_set_alt(c->u, (unsigned)c->uc.vs_iface, 0, &packet);    /* give the USB bandwidth back */
    c->streaming = 0;
}

void cam_counters(struct cam *c, unsigned long *good_frames, unsigned long *bad_frames)
{
    *good_frames = c->good;
    *bad_frames = c->bad;
}
