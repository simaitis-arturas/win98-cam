/* uvc.h - USB Video Class, the parts a first capture needs (no Win32 here:
 * host-tested). UVC 1.0 / 1.1 / 1.5 cameras, uncompressed and MJPEG formats. */
#ifndef UVC_H
#define UVC_H

#define UVC_MAX_FORMATS   8
#define UVC_MAX_FRAMES    48
#define UVC_MAX_ALTS      16
#define UVC_MAX_INTERVALS 8

/* requests and controls */
#define UVC_SET_CUR 0x01
#define UVC_GET_CUR 0x81
#define UVC_GET_MIN 0x82
#define UVC_GET_MAX 0x83
#define UVC_GET_RES 0x84
#define UVC_GET_DEF 0x87
#define UVC_VS_PROBE  0x01
#define UVC_VS_COMMIT 0x02

enum { UVC_FMT_OTHER, UVC_FMT_YUY2, UVC_FMT_NV12, UVC_FMT_MJPEG };

struct uvc_frame {
    unsigned char format_index, frame_index;    /* as the camera numbers them */
    unsigned width, height;
    unsigned long max_size, default_interval;   /* interval in 100 ns units */
    int continuous;                             /* interval[0..2] = min, max, step */
    int nintervals;
    unsigned long interval[UVC_MAX_INTERVALS];
};

struct uvc_format {
    unsigned char index, kind, bpp;
    unsigned char guid[16];
    int first_frame, nframes;                   /* into uvc_cam.frame[] */
};

struct uvc_alt {
    unsigned char alt, ep;
    unsigned long packet;                       /* bytes per (micro)frame */
};

struct uvc_cam {
    unsigned vid, pid, bcd_usb, bcd_uvc;
    int vc_iface, vs_iface;                     /* -1 when missing */
    int pu_id;                                  /* processing unit, 0 when missing */
    unsigned long pu_controls;                  /* its bmControls (UVC_PU_* bits) */
    unsigned long clock;
    unsigned char vs_ep;
    int nformats, nframes, nalts;
    struct uvc_format format[UVC_MAX_FORMATS];
    struct uvc_frame frame[UVC_MAX_FRAMES];
    struct uvc_alt alt[UVC_MAX_ALTS];           /* streaming settings with an iso IN endpoint */
};

/* the picture controls of the processing unit, by their Windows number
 * (KSPROPERTY_VIDEOPROCAMP_*): which bmControls bit says the camera has it,
 * the UVC control selector, its size and whether it is signed */
struct uvc_pu_control {
    int ks_id, bit;
    unsigned char selector, size, is_signed;
};
#define UVC_PU_CONTROLS 9
extern const struct uvc_pu_control uvc_pu_table[UVC_PU_CONTROLS];
/* a value from the camera (little endian, size bytes) as a number, and back */
long uvc_ctl_value(const struct uvc_pu_control *k, const unsigned char *raw);
void uvc_ctl_raw(const struct uvc_pu_control *k, long v, unsigned char *raw);

/* desc: device descriptor (18 bytes) followed by the configuration descriptor.
 * Returns 1 when a video streaming interface was found. */
int uvc_parse(const unsigned char *desc, unsigned len, struct uvc_cam *c);

/* "YUY2", "MJPEG", ... */
const char *uvc_format_name(int kind);

/* a small frame for a first capture: the smallest uncompressed YUY2 frame,
 * else the smallest MJPEG one. Returns the frame's index in c->frame, or -1. */
int uvc_choose_frame(const struct uvc_cam *c);
/* the setting with the smallest packet that still carries need bytes
 * (the largest when none does); index into c->alt, or -1 */
int uvc_pick_alt(const struct uvc_cam *c, unsigned long need);
/* the format a frame belongs to, or 0 */
const struct uvc_format *uvc_frame_format(const struct uvc_cam *c, const struct uvc_frame *f);

/* the probe / commit control block */
struct uvc_probe {
    unsigned hint;
    unsigned char format_index, frame_index;
    unsigned long interval;
    unsigned key_rate, p_rate, quality, window, delay;
    unsigned long max_frame, max_payload;
    unsigned long clock;                        /* UVC 1.1 and later */
    unsigned char framing, preferred, min_version, max_version;
};
unsigned uvc_probe_size(unsigned bcd_uvc);      /* 26 (1.0) or 34 (1.1+) */
void uvc_probe_pack(const struct uvc_probe *p, unsigned char *out, unsigned size);
void uvc_probe_unpack(const unsigned char *in, unsigned size, struct uvc_probe *p);

/* frame assembly from isochronous payloads (header + data), two buffers so a
 * finished frame stays readable while the next one fills */
struct uvc_asm {
    unsigned char *buf[2];
    unsigned long cap, len, expected;           /* expected 0: any size (MJPEG) */
    int cur, fid, error, started;
    int done;                                   /* buffer index of the last finished frame */
    unsigned long done_len;
    int done_ok;
    unsigned long frames, good, bad, bad_headers;
};
void uvc_asm_init(struct uvc_asm *a, unsigned char *buf0, unsigned char *buf1, unsigned long cap,
                  unsigned long expected);
/* one packet; returns 1 when a frame finished (see done, done_len, done_ok) */
int uvc_asm_feed(struct uvc_asm *a, const unsigned char *p, unsigned n);
/* data was lost (driver gap or a failed packet): the current frame is bad */
void uvc_asm_lost(struct uvc_asm *a);

#endif
