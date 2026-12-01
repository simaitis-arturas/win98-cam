/* uvc.c - see uvc.h */
#include "uvc.h"

static unsigned le16(const unsigned char *p) { return p[0] | (p[1] << 8); }
static unsigned long le32(const unsigned char *p)
{
    return p[0] | (p[1] << 8) | ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}
static void put16(unsigned char *p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); }
static void put32(unsigned char *p, unsigned long v)
{
    put16(p, (unsigned)(v & 0xFFFF));
    put16(p + 2, (unsigned)(v >> 16));
}

static void zero(void *d, unsigned long n)
{
    unsigned char *p = d;
    while (n--)
        *p++ = 0;
}

static void copy(void *d, const void *s, unsigned long n)
{
    unsigned char *a = d;
    const unsigned char *b = s;
    while (n--)
        *a++ = *b++;
}

/* {32595559-0000-0010-8000-00AA00389B71} and friends: FOURCC + fixed tail */
static int guid_kind(const unsigned char *g)
{
    static const unsigned char tail[12] = { 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 };
    int i;
    for (i = 0; i < 12; i++)
        if (g[4 + i] != tail[i])
            return UVC_FMT_OTHER;
    if (g[0] == 'Y' && g[1] == 'U' && g[2] == 'Y' && g[3] == '2')
        return UVC_FMT_YUY2;
    if (g[0] == 'N' && g[1] == 'V' && g[2] == '1' && g[3] == '2')
        return UVC_FMT_NV12;
    return UVC_FMT_OTHER;
}

const char *uvc_format_name(int kind)
{
    switch (kind) {
    case UVC_FMT_YUY2: return "YUY2 (uncompressed)";
    case UVC_FMT_NV12: return "NV12 (uncompressed)";
    case UVC_FMT_MJPEG: return "MJPEG";
    }
    return "other";
}

static void add_frame(struct uvc_cam *c, const unsigned char *d, unsigned len)
{
    struct uvc_frame *f;
    struct uvc_format *fmt;
    unsigned n, i;
    if (c->nframes >= UVC_MAX_FRAMES || c->nformats == 0 || len < 26)
        return;
    fmt = &c->format[c->nformats - 1];
    f = &c->frame[c->nframes];
    zero(f, sizeof(*f));
    f->format_index = fmt->index;
    f->frame_index = d[3];
    f->width = le16(d + 5);
    f->height = le16(d + 7);
    f->max_size = le32(d + 17);
    f->default_interval = le32(d + 21);
    n = d[25];
    if (n == 0) {
        f->continuous = 1;
        f->nintervals = len >= 38 ? 3 : 0;
        for (i = 0; i < (unsigned)f->nintervals; i++)
            f->interval[i] = le32(d + 26 + 4 * i);
    } else {
        for (i = 0; i < n && i < UVC_MAX_INTERVALS && 26 + 4 * i + 4 <= len; i++)
            f->interval[f->nintervals++] = le32(d + 26 + 4 * i);
    }
    if (fmt->nframes == 0)
        fmt->first_frame = c->nframes;
    fmt->nframes++;
    c->nframes++;
}

int uvc_parse(const unsigned char *desc, unsigned len, struct uvc_cam *c)
{
    const unsigned char *p, *end;
    int cls = -1, sub = -1, iface = -1, alt = 0;

    zero(c, sizeof(*c));
    c->vc_iface = c->vs_iface = -1;
    if (len < 18 + 9)
        return 0;
    c->bcd_usb = le16(desc + 2);
    c->vid = le16(desc + 8);
    c->pid = le16(desc + 10);
    p = desc + 18;
    end = desc + len;
    if (le16(p + 2) < (unsigned)(end - p))
        end = p + le16(p + 2);
    while (p + 2 <= end && p[0] >= 2 && p + p[0] <= end) {
        unsigned l = p[0], t = p[1];
        if (t == 0x04 && l >= 9) {                 /* interface */
            iface = p[2];
            alt = p[3];
            cls = p[5];
            sub = p[6];
            if (cls == 0x0E && sub == 1 && c->vc_iface < 0)
                c->vc_iface = iface;
            if (cls == 0x0E && sub == 2 && c->vs_iface < 0)
                c->vs_iface = iface;
        } else if (t == 0x24 && cls == 0x0E && l >= 3) {    /* class-specific interface */
            if (sub == 1 && p[2] == 0x01 && l >= 12 && iface == c->vc_iface) {
                c->bcd_uvc = le16(p + 3);
                c->clock = le32(p + 7);
            } else if (sub == 1 && p[2] == 0x05 && l >= 8 && iface == c->vc_iface && !c->pu_id) {
                unsigned k, sz = p[7];               /* processing unit */
                c->pu_id = p[3];
                for (k = 0; k < sz && k < 4 && 8 + k < l; k++)
                    c->pu_controls |= (unsigned long)p[8 + k] << (8 * k);
            } else if (sub == 2 && iface == c->vs_iface) {
                switch (p[2]) {
                case 0x01:                          /* input header */
                    if (l >= 7)
                        c->vs_ep = p[6];
                    break;
                case 0x04:                          /* uncompressed format */
                case 0x06:                          /* MJPEG format */
                    if (c->nformats < UVC_MAX_FORMATS && l >= 11) {
                        struct uvc_format *f = &c->format[c->nformats++];
                        zero(f, sizeof(*f));
                        f->index = p[3];
                        if (p[2] == 0x04 && l >= 27) {
                            copy(f->guid, p + 5, 16);
                            f->kind = (unsigned char)guid_kind(p + 5);
                            f->bpp = p[21];
                        } else {
                            f->kind = UVC_FMT_MJPEG;
                        }
                    }
                    break;
                case 0x05:                          /* uncompressed frame */
                case 0x07:                          /* MJPEG frame */
                    add_frame(c, p, l);
                    break;
                }
            }
        } else if (t == 0x05 && l >= 7 && cls == 0x0E && sub == 2 && iface == c->vs_iface) {
            /* an isochronous IN endpoint of a streaming setting */
            if ((p[3] & 3) == 1 && (p[2] & 0x80) && c->nalts < UVC_MAX_ALTS) {
                unsigned w = le16(p + 4);
                struct uvc_alt *a = &c->alt[c->nalts++];
                a->alt = (unsigned char)alt;
                a->ep = p[2];
                a->packet = (unsigned long)(w & 0x7FF) * (((w >> 11) & 3) + 1);
            }
        }
        p += l;
    }
    return c->vs_iface >= 0;
}

const struct uvc_format *uvc_frame_format(const struct uvc_cam *c, const struct uvc_frame *f)
{
    int i;
    for (i = 0; i < c->nformats; i++)
        if (c->format[i].index == f->format_index)
            return &c->format[i];
    return 0;
}

int uvc_choose_frame(const struct uvc_cam *c)
{
    int kinds[2] = { UVC_FMT_YUY2, UVC_FMT_MJPEG }, k, i, best = -1;
    for (k = 0; k < 2 && best < 0; k++)
        for (i = 0; i < c->nframes; i++) {
            const struct uvc_format *f = uvc_frame_format(c, &c->frame[i]);
            unsigned long px = (unsigned long)c->frame[i].width * c->frame[i].height;
            if (!f || f->kind != kinds[k] || px == 0)
                continue;
            if (best < 0 || px < (unsigned long)c->frame[best].width * c->frame[best].height)
                best = i;
        }
    return best;
}

int uvc_pick_alt(const struct uvc_cam *c, unsigned long need)
{
    int i, best = -1, biggest = -1;
    for (i = 0; i < c->nalts; i++) {
        if (biggest < 0 || c->alt[i].packet > c->alt[biggest].packet)
            biggest = i;
        if (c->alt[i].packet >= need && (best < 0 || c->alt[i].packet < c->alt[best].packet))
            best = i;
    }
    return best >= 0 ? best : biggest;
}

unsigned uvc_probe_size(unsigned bcd_uvc)
{
    return bcd_uvc >= 0x0110 ? 34 : 26;
}

void uvc_probe_pack(const struct uvc_probe *p, unsigned char *o, unsigned size)
{
    zero(o, size);
    put16(o + 0, p->hint);
    o[2] = p->format_index;
    o[3] = p->frame_index;
    put32(o + 4, p->interval);
    put16(o + 8, p->key_rate);
    put16(o + 10, p->p_rate);
    put16(o + 12, p->quality);
    put16(o + 14, p->window);
    put16(o + 16, p->delay);
    put32(o + 18, p->max_frame);
    put32(o + 22, p->max_payload);
    if (size >= 34) {
        put32(o + 26, p->clock);
        o[30] = p->framing;
        o[31] = p->preferred;
        o[32] = p->min_version;
        o[33] = p->max_version;
    }
}

void uvc_probe_unpack(const unsigned char *i, unsigned size, struct uvc_probe *p)
{
    zero(p, sizeof(*p));
    if (size < 26)
        return;
    p->hint = le16(i);
    p->format_index = i[2];
    p->frame_index = i[3];
    p->interval = le32(i + 4);
    p->key_rate = le16(i + 8);
    p->p_rate = le16(i + 10);
    p->quality = le16(i + 12);
    p->window = le16(i + 14);
    p->delay = le16(i + 16);
    p->max_frame = le32(i + 18);
    p->max_payload = le32(i + 22);
    if (size >= 34) {
        p->clock = le32(i + 26);
        p->framing = i[30];
        p->preferred = i[31];
        p->min_version = i[32];
        p->max_version = i[33];
    }
}

/* ------------------------------------------------------- frame assembly */

void uvc_asm_init(struct uvc_asm *a, unsigned char *buf0, unsigned char *buf1, unsigned long cap,
                  unsigned long expected)
{
    zero(a, sizeof(*a));
    a->buf[0] = buf0;
    a->buf[1] = buf1;
    a->cap = cap;
    a->expected = expected;
    a->fid = -1;
    a->done = -1;
}

static int finish(struct uvc_asm *a)
{
    int ok = !a->error && a->len > 0 && (!a->expected || a->len == a->expected);
    if (a->len == 0 && !a->error)
        return 0;                                   /* nothing collected */
    a->frames++;
    if (ok)
        a->good++;
    else
        a->bad++;
    a->done = a->cur;
    a->done_len = a->len;
    a->done_ok = ok;
    a->cur ^= 1;
    a->len = 0;
    a->error = 0;
    return 1;
}

int uvc_asm_feed(struct uvc_asm *a, const unsigned char *p, unsigned n)
{
    unsigned hle, bfh, fid, data;
    int finished = 0;
    if (n < 2 || p[0] < 2 || p[0] > n) {
        a->bad_headers++;
        a->error = 1;
        return 0;
    }
    hle = p[0];
    bfh = p[1];
    fid = bfh & 1;
    /* the frame ID toggles at every new frame: a frame without EOF ends here */
    if (a->started && (int)fid != a->fid)
        finished = finish(a);
    a->fid = (int)fid;
    a->started = 1;
    if (bfh & 0x40)
        a->error = 1;                               /* the camera flags an error */
    data = n - hle;
    if (data) {
        if (a->len + data > a->cap)
            a->error = 1;
        else {
            copy(a->buf[a->cur] + a->len, p + hle, data);
            a->len += data;
        }
    }
    if (bfh & 0x02) {                               /* end of frame */
        if (finished) {
            /* two frames finished by one packet: keep the first one's result,
             * count the second */
            int ok = !a->error && a->len > 0 && (!a->expected || a->len == a->expected);
            a->frames++;
            if (ok)
                a->good++;
            else
                a->bad++;
            a->len = 0;
            a->error = 0;
        } else
            finished = finish(a);
        a->started = 0;                             /* next packet starts a new frame */
    }
    return finished;
}

void uvc_asm_lost(struct uvc_asm *a)
{
    if (a->started || a->len)
        a->error = 1;
}

/* processing unit control selectors (UVC 1.0 A.9.5) and bmControls bits
 * (3.7.2.5); the KS numbers are KSPROPERTY_VIDEOPROCAMP_* (ksmedia.h) */
const struct uvc_pu_control uvc_pu_table[UVC_PU_CONTROLS] = {
    { 0, 0, 0x02, 2, 1 },       /* brightness */
    { 1, 1, 0x03, 2, 0 },       /* contrast */
    { 2, 2, 0x06, 2, 1 },       /* hue */
    { 3, 3, 0x07, 2, 0 },       /* saturation */
    { 4, 4, 0x08, 2, 0 },       /* sharpness */
    { 5, 5, 0x09, 2, 0 },       /* gamma */
    { 7, 6, 0x0A, 2, 0 },       /* white balance (temperature) */
    { 8, 8, 0x01, 2, 0 },       /* backlight compensation */
    { 9, 9, 0x04, 2, 0 },       /* gain */
};

long uvc_ctl_value(const struct uvc_pu_control *k, const unsigned char *raw)
{
    unsigned long v = 0;
    unsigned i;
    for (i = 0; i < k->size; i++)
        v |= (unsigned long)raw[i] << (8 * i);
    if (k->is_signed && k->size < 4 && (v & (1ul << (8 * k->size - 1))))
        v |= ~0ul << (8 * k->size);
    return (long)v;
}

void uvc_ctl_raw(const struct uvc_pu_control *k, long v, unsigned char *raw)
{
    unsigned i;
    for (i = 0; i < k->size; i++)
        raw[i] = (unsigned char)((unsigned long)v >> (8 * i));
}
