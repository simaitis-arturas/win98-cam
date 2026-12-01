/* usb98_dev.h - the Windows side's view of usb98: its state, which
 * win98/stream.c keeps in the device extension, and opening and closing
 * the device. Camera types see only usb98.h. */
#ifndef USB98_DEV_H
#define USB98_DEV_H
#include <ntddk.h>
#include <usb.h>
#include <usbdlib.h>
#include <usbioctl.h>
#include "usb98.h"

#define USB98_NURBS   6         /* isochronous transfers kept in flight */
#define USB98_PACKETS 32        /* per transfer: 4 ms at high speed */

struct usb98_urb {
    struct usb98 *u;
    PIRP irp;
    PURB urb;
    ULONG urb_size;
    unsigned char *buf;
    int busy, errors;
};

struct usb98 {
    PDEVICE_OBJECT lower;           /* URBs go here */
    KSPIN_LOCK lock;
    KEVENT idle;
    USBD_CONFIGURATION_HANDLE cfg;
    unsigned char *desc;            /* device descriptor (18) + configuration descriptor */
    ULONG desc_len;
    /* isochronous streaming */
    USBD_PIPE_HANDLE iso_pipe;
    ULONG iso_packet;
    int stop_iso;
    ULONG in_flight;
    struct usb98_urb x[USB98_NURBS];
    void (*packet)(void *ctx, const unsigned char *p, unsigned long n);
    void (*lost)(void *ctx);
    void *ctx;
    /* for DevScan */
    ULONG errors, last_status;
};

/* PASSIVE_LEVEL: read the descriptors and set the configuration, every
 * interface in setting 0. *step: 1 to 9 where it failed (DevScan) */
NTSTATUS usb_open(struct usb98 *u, PDEVICE_OBJECT lower, ULONG *step);
void usb_close(struct usb98 *u);

#endif
