/* usb98.h - Windows 98's USB, as a camera type uses it (no Windows header:
 * the camera type is tested on the host against a stand-in). Statuses are
 * NTSTATUS values (cam.h's CAM_*). */
#ifndef USB98_H
#define USB98_H

struct usb98;

/* the device descriptor (18 bytes) followed by the configuration
 * descriptor, read when the device started; 0 when there is none */
const unsigned char *usb_desc(struct usb98 *u, unsigned long *len);

/* a class request to an interface (low byte of index) or to one of its
 * units (high byte). in: data receives up to len bytes, *got how many */
long usb_class_request(struct usb98 *u, int in, unsigned char req, unsigned short value, unsigned short index,
                       unsigned char *data, unsigned long len, unsigned long *got);

/* an alternate setting; *packet gets the bytes per (micro)frame of its
 * isochronous IN endpoint, 0 when it has none */
long usb_set_alt(struct usb98 *u, unsigned iface, unsigned alt, unsigned long *packet);

/* isochronous IN on the setting chosen last: packets are handed to packet()
 * as they arrive, a lost one is reported to lost() (DISPATCH_LEVEL, one
 * transfer at a time) until usb_iso_stop */
long usb_iso_start(struct usb98 *u, void (*packet)(void *ctx, const unsigned char *p, unsigned long n),
                   void (*lost)(void *ctx), void *ctx);
/* PASSIVE_LEVEL: stop and wait for every transfer. 1 when all came back
 * (only then may what packet() writes into be freed) */
int usb_iso_stop(struct usb98 *u);

#endif
