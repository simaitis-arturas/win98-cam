/* cam.h - what the Windows side needs from a camera type, and what it gives
 * the camera type in return.
 *
 *   win98/stream.c     Windows 98's video capture (STREAM.SYS): formats,
 *                      reads, picture controls, registry notes for DevScan
 *   ------------------------------------------------------------- cam.h
 *   uvc/uvc_cam.c      USB Video Class cameras (uvc/uvc.c: descriptors,
 *                      payloads)
 *   ----------------------------------------------------- win98/usb98.h
 *   win98/usb98.c      Windows 98's USB: requests, settings, isochronous
 *                      transfers
 *
 * The driver links one camera type. The Windows side and usb98 name no
 * camera type, and the camera type calls nothing of Windows but usb98.h and
 * the three functions at the end of this file; tools/check_layers.sh fails
 * the build otherwise. No Windows header here: the camera type is tested
 * on the host. */
#ifndef CAM_H
#define CAM_H

/* status: NTSTATUS values, so that the numbers DevScan shows stay the same.
 * Through int, so that they are negative with a 64-bit long too (the host
 * tests) and not only with Windows 98's 32-bit one. */
typedef long cam_status;
#define CAM_STATUS(v)   ((cam_status)(int)(v))
#define CAM_OK          0L
#define CAM_EFAIL       CAM_STATUS(0xC0000001u)     /* STATUS_UNSUCCESSFUL */
#define CAM_EINVAL      CAM_STATUS(0xC000000Du)     /* STATUS_INVALID_PARAMETER */
#define CAM_ENOMEM      CAM_STATUS(0xC000009Au)     /* STATUS_INSUFFICIENT_RESOURCES */
#define CAM_ENOTREADY   CAM_STATUS(0xC00000A3u)     /* STATUS_DEVICE_NOT_READY */
#define CAM_ECONFIG     CAM_STATUS(0xC0000182u)     /* STATUS_DEVICE_CONFIGURATION_ERROR */
#define CAM_FAILED(s)   ((s) < 0)

struct usb98;                   /* win98/usb98.h */
struct cam;                     /* the camera type's state, cam_state_size bytes */

/* the picture sizes the camera delivers as YUY2, in the camera's order */
#define CAM_MAX_SIZES 48
struct cam_size {
    unsigned w, h;              /* w even */
    long long interval;         /* the camera's default frame interval, 100 ns units */
    long long fastest;          /* the shortest one it offers */
};

/* the picture controls it has, by Windows' number for them
 * (KSPROPERTY_VIDEOPROCAMP_*: 0 brightness, 1 contrast, ...) */
#define CAM_MAX_CONTROLS 16
struct cam_control {
    int ks_id;
    long min, max, step, def;
};

struct cam_info {
    const unsigned short *name; /* UTF-16, with its terminating 0 */
    unsigned name_bytes;        /* including the terminating 0 */
    int nsizes;
    struct cam_size size[CAM_MAX_SIZES];
    int ncontrols;
    struct cam_control control[CAM_MAX_CONTROLS];
};

extern const unsigned cam_state_size;

/* PASSIVE_LEVEL. *step is the place it got to, shown by DevScan (10, 11 here;
 * 20 to 25 in cam_start). The USB device is open and configured. */
cam_status cam_attach(struct cam *c, struct usb98 *u, void *owner, struct cam_info *info, unsigned long *step);
cam_status cam_start(struct cam *c, int size, long long interval, unsigned long *step);
void cam_stop(struct cam *c);   /* waits until streaming has stopped */
cam_status cam_ctl(struct cam *c, int set, int ks_id, long *value);
void cam_counters(struct cam *c, unsigned long *good_frames, unsigned long *bad_frames);

/* given by the Windows side */
/* a finished, good frame (DISPATCH_LEVEL, from a transfer's completion):
 * w x h x 2 bytes of YUY2, valid until the next frame finishes */
void cam_frame(void *owner, const unsigned char *yuy2);
void *os_alloc(unsigned long bytes);    /* zeroed, non-paged; 0 when there is none */
void os_free(void *p);

#endif
