/* usb98.c - Windows 98's USB (USBD) for a camera type: descriptors, the
 * configuration, class requests, alternate settings and isochronous IN
 * transfers. Knows no camera. Imports: only what Win98 SE's NTKERN and
 * USBD export (tools/check_imports.py). */
#include "usb98_dev.h"
#include "cam.h"

#define TAG         0x6D433839u     /* pool tag "98Cm" */
#define CMD_TIMEOUT 2000            /* ms */
#define MAX_XFER    65536
#define MAX_ERRORS  50              /* consecutive failed transfers before streaming stops */
#define MAX_DESC    4096

void *os_alloc(unsigned long n)
{
    void *p = ExAllocatePoolWithTag(NonPagedPool, n, TAG);
    if (p)
        memset(p, 0, n);
    return p;
}

void os_free(void *p)
{
    if (p)
        ExFreePool(p);
}

static void free_ptr(void *pp)
{
    void **p = pp;
    if (*p) {
        ExFreePool(*p);
        *p = NULL;
    }
}

static NTSTATUS submit_urb(struct usb98 *u, PURB urb)
{
    KEVENT ev;
    IO_STATUS_BLOCK iosb;
    PIRP irp;
    PIO_STACK_LOCATION sp;
    NTSTATUS st;

    KeInitializeEvent(&ev, NotificationEvent, FALSE);
    irp = IoBuildDeviceIoControlRequest(IOCTL_INTERNAL_USB_SUBMIT_URB, u->lower, NULL, 0, NULL, 0,
                                        TRUE, &ev, &iosb);
    if (!irp)
        return STATUS_INSUFFICIENT_RESOURCES;
    sp = IoGetNextIrpStackLocation(irp);
    sp->Parameters.Others.Argument1 = urb;
    st = IoCallDriver(u->lower, irp);
    if (st == STATUS_PENDING) {
        LARGE_INTEGER t;
        t.QuadPart = -10000LL * CMD_TIMEOUT;
        if (KeWaitForSingleObject(&ev, Executive, KernelMode, FALSE, &t) == STATUS_TIMEOUT) {
            IoCancelIrp(irp);
            KeWaitForSingleObject(&ev, Executive, KernelMode, FALSE, NULL);
        }
        st = iosb.Status;
    }
    if (NT_SUCCESS(st) && !USBD_SUCCESS(urb->UrbHeader.Status))
        st = STATUS_UNSUCCESSFUL;
    if (!NT_SUCCESS(st)) {
        u->errors++;
        u->last_status = (ULONG)st;
    }
    return st;
}

static NTSTATUS get_descriptor(struct usb98 *u, UCHAR type, void *buf, ULONG len, ULONG *got)
{
    URB r;
    unsigned char *tmp = os_alloc(len);
    NTSTATUS st;
    *got = 0;
    if (!tmp)
        return STATUS_INSUFFICIENT_RESOURCES;
    memset(&r, 0, sizeof(r));
    UsbBuildGetDescriptorRequest(&r, sizeof(struct _URB_CONTROL_DESCRIPTOR_REQUEST), type, 0, 0, tmp, NULL, len, NULL);
    st = submit_urb(u, &r);
    if (NT_SUCCESS(st)) {
        ULONG n = r.UrbControlDescriptorRequest.TransferBufferLength;
        *got = n < len ? n : len;
        memcpy(buf, tmp, *got);
    }
    ExFreePool(tmp);
    return st;
}

const unsigned char *usb_desc(struct usb98 *u, unsigned long *len)
{
    *len = u->desc_len;
    return u->desc_len > 18 ? u->desc : NULL;
}

long usb_class_request(struct usb98 *u, int in, unsigned char req, unsigned short value, unsigned short index,
                       unsigned char *data, unsigned long len, unsigned long *got)
{
    URB r;
    unsigned char *buf = os_alloc(len ? len : 1);
    NTSTATUS st;
    if (got)
        *got = 0;
    if (!buf)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (!in)
        memcpy(buf, data, len);
    memset(&r, 0, sizeof(r));
    UsbBuildVendorRequest(&r, URB_FUNCTION_CLASS_INTERFACE, sizeof(struct _URB_CONTROL_VENDOR_OR_CLASS_REQUEST),
                          in ? (USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK) : USBD_TRANSFER_DIRECTION_OUT,
                          0, req, value, index, buf, NULL, len, NULL);
    st = submit_urb(u, &r);
    if (NT_SUCCESS(st) && in) {
        ULONG n = r.UrbControlVendorClassRequest.TransferBufferLength;
        if (n > len)
            n = len;
        memcpy(data, buf, n);
        if (got)
            *got = n;
    }
    ExFreePool(buf);
    return st;
}

static PUSB_CONFIGURATION_DESCRIPTOR config(struct usb98 *u)
{
    return u->desc_len > 18 ? (PUSB_CONFIGURATION_DESCRIPTOR)(u->desc + 18) : NULL;
}

/* bytes per (micro)frame: wMaxPacketSize bits 0-10 x (1 + bits 11-12) */
static ULONG endpoint_packet(struct usb98 *u, PUSB_INTERFACE_DESCRIPTOR id, UCHAR address)
{
    PUSB_CONFIGURATION_DESCRIPTOR cd = config(u);
    unsigned char *p = (unsigned char *)id + id->bLength, *end = (unsigned char *)cd + cd->wTotalLength;
    while (p + 2 <= end && p[0] >= 2 && p + p[0] <= end && p[1] != USB_INTERFACE_DESCRIPTOR_TYPE) {
        if (p[1] == USB_ENDPOINT_DESCRIPTOR_TYPE && p[0] >= 7 && p[2] == address) {
            ULONG w = p[4] | (p[5] << 8);
            return (w & 0x7FF) * (((w >> 11) & 3) + 1);
        }
        p += p[0];
    }
    return 0;
}

long usb_set_alt(struct usb98 *u, unsigned iface, unsigned alt, unsigned long *packet)
{
    PUSB_CONFIGURATION_DESCRIPTOR cd = config(u);
    PUSB_INTERFACE_DESCRIPTOR id;
    PURB urb;
    ULONG n, size, i;
    NTSTATUS st;

    *packet = 0;
    if (!cd)
        return STATUS_DEVICE_NOT_READY;
    id = USBD_ParseConfigurationDescriptorEx(cd, cd, (LONG)iface, (LONG)alt, -1, -1, -1);
    if (!id)
        return STATUS_INVALID_PARAMETER;
    n = id->bNumEndpoints;
    size = sizeof(struct _URB_SELECT_INTERFACE) + (n > 1 ? (n - 1) * sizeof(USBD_PIPE_INFORMATION) : 0);
    urb = os_alloc(size);
    if (!urb)
        return STATUS_INSUFFICIENT_RESOURCES;
    UsbBuildSelectInterfaceRequest(urb, (USHORT)size, u->cfg, (UCHAR)iface, (UCHAR)alt);
    urb->UrbSelectInterface.Interface.Length =
        (USHORT)(sizeof(USBD_INTERFACE_INFORMATION) + (n > 1 ? (n - 1) * sizeof(USBD_PIPE_INFORMATION) : 0));
    for (i = 0; i < n; i++)
        urb->UrbSelectInterface.Interface.Pipes[i].MaximumTransferSize = MAX_XFER;
    st = submit_urb(u, urb);
    u->iso_pipe = NULL;
    u->iso_packet = 0;
    if (NT_SUCCESS(st)) {
        PUSBD_INTERFACE_INFORMATION ii = &urb->UrbSelectInterface.Interface;
        for (i = 0; i < ii->NumberOfPipes && i < n; i++) {
            PUSBD_PIPE_INFORMATION pi = &ii->Pipes[i];
            if (pi->PipeType == UsbdPipeTypeIsochronous && (pi->EndpointAddress & 0x80)) {
                ULONG bytes = endpoint_packet(u, id, pi->EndpointAddress);
                if (bytes < pi->MaximumPacketSize)
                    bytes = pi->MaximumPacketSize;
                u->iso_pipe = pi->PipeHandle;
                u->iso_packet = bytes;
                break;
            }
        }
    }
    ExFreePool(urb);
    *packet = u->iso_pipe ? u->iso_packet : 0;
    return st;
}

NTSTATUS usb_open(struct usb98 *u, PDEVICE_OBJECT lower, ULONG *step)
{
    USB_DEVICE_DESCRIPTOR dd;
    PUSB_CONFIGURATION_DESCRIPTOR cd;
    PUSBD_INTERFACE_LIST_ENTRY list = NULL;
    PURB urb = NULL;
    NTSTATUS st;
    ULONG got, total, i, n;
    unsigned char hdr[9];

    u->lower = lower;
    KeInitializeSpinLock(&u->lock);
    KeInitializeEvent(&u->idle, NotificationEvent, TRUE);
#define FAIL(s, status) do { *step = (s); st = (status); goto out; } while (0)
    u->desc = os_alloc(18 + MAX_DESC);
    if (!u->desc)
        FAIL(1, STATUS_INSUFFICIENT_RESOURCES);
    st = get_descriptor(u, USB_DEVICE_DESCRIPTOR_TYPE, &dd, sizeof(dd), &got);
    if (!NT_SUCCESS(st) || got < sizeof(dd))
        FAIL(2, NT_SUCCESS(st) ? STATUS_UNSUCCESSFUL : st);
    memcpy(u->desc, &dd, sizeof(dd));
    st = get_descriptor(u, USB_CONFIGURATION_DESCRIPTOR_TYPE, hdr, sizeof(hdr), &got);
    if (!NT_SUCCESS(st) || got < sizeof(hdr))
        FAIL(3, NT_SUCCESS(st) ? STATUS_UNSUCCESSFUL : st);
    total = hdr[2] | (hdr[3] << 8);
    if (total < sizeof(hdr) || total > MAX_DESC)
        FAIL(4, STATUS_UNSUCCESSFUL);
    st = get_descriptor(u, USB_CONFIGURATION_DESCRIPTOR_TYPE, u->desc + 18, total, &got);
    if (!NT_SUCCESS(st) || got < total)
        FAIL(5, NT_SUCCESS(st) ? STATUS_UNSUCCESSFUL : st);
    u->desc_len = 18 + total;
    cd = config(u);
    list = os_alloc(sizeof(*list) * (cd->bNumInterfaces + 1));
    if (!list)
        FAIL(6, STATUS_INSUFFICIENT_RESOURCES);
    for (i = 0, n = 0; i < cd->bNumInterfaces; i++) {
        PUSB_INTERFACE_DESCRIPTOR id = USBD_ParseConfigurationDescriptorEx(cd, cd, (LONG)i, 0, -1, -1, -1);
        if (id)
            list[n++].InterfaceDescriptor = id;
    }
    if (n == 0)
        FAIL(7, STATUS_UNSUCCESSFUL);
    urb = USBD_CreateConfigurationRequestEx(cd, list);
    if (!urb)
        FAIL(8, STATUS_INSUFFICIENT_RESOURCES);
    st = submit_urb(u, urb);
    if (!NT_SUCCESS(st))
        FAIL(9, st);
    u->cfg = urb->UrbSelectConfiguration.ConfigurationHandle;
    st = STATUS_SUCCESS;
out:
    u->last_status = (ULONG)st;
    free_ptr(&urb);
    free_ptr(&list);
    return st;
#undef FAIL
}

void usb_close(struct usb98 *u)
{
    free_ptr(&u->desc);
    u->desc_len = 0;
}

/* ------------------------------------------------------------ isochronous */

static NTSTATUS NTAPI iso_done(PDEVICE_OBJECT unused, PIRP irp, PVOID ctx);

static void iso_submit(struct usb98_urb *c)
{
    struct usb98 *u = c->u;
    struct _URB_ISOCH_TRANSFER *t = &c->urb->UrbIsochronousTransfer;
    PIO_STACK_LOCATION sp;
    CCHAR stack = u->lower->StackSize;
    ULONG i;

    memset(c->urb, 0, c->urb_size);
    t->Hdr.Length = (USHORT)c->urb_size;
    t->Hdr.Function = URB_FUNCTION_ISOCH_TRANSFER;
    t->PipeHandle = u->iso_pipe;
    t->TransferFlags = USBD_TRANSFER_DIRECTION_IN | USBD_START_ISO_TRANSFER_ASAP | USBD_SHORT_TRANSFER_OK;
    t->TransferBuffer = c->buf;
    t->TransferBufferLength = USB98_PACKETS * u->iso_packet;
    t->NumberOfPackets = USB98_PACKETS;
    for (i = 0; i < USB98_PACKETS; i++)
        t->IsoPacket[i].Offset = i * u->iso_packet;
    IoInitializeIrp(c->irp, IoSizeOfIrp(stack), stack);
    sp = IoGetNextIrpStackLocation(c->irp);
    sp->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    sp->Parameters.DeviceIoControl.IoControlCode = IOCTL_INTERNAL_USB_SUBMIT_URB;
    sp->Parameters.Others.Argument1 = c->urb;
    IoSetCompletionRoutine(c->irp, iso_done, c, TRUE, TRUE, TRUE);
    IoCallDriver(u->lower, c->irp);
}

/* lock held */
static void urb_idle(struct usb98 *u, struct usb98_urb *c)
{
    c->busy = 0;
    if (--u->in_flight == 0)
        KeSetEvent(&u->idle, IO_NO_INCREMENT, FALSE);
}

static NTSTATUS NTAPI iso_done(PDEVICE_OBJECT unused, PIRP irp, PVOID ctx)
{
    struct usb98_urb *c = ctx;
    struct usb98 *u = c->u;
    struct _URB_ISOCH_TRANSFER *t = &c->urb->UrbIsochronousTransfer;
    NTSTATUS st = irp->IoStatus.Status;
    KIRQL irql;
    ULONG i, ok = 0;
    int again = 0, take;

    KeAcquireSpinLock(&u->lock, &irql);
    take = st != STATUS_CANCELLED && st != STATUS_DEVICE_NOT_CONNECTED && !u->stop_iso;
    KeReleaseSpinLock(&u->lock, irql);
    /* the packets, to the camera type: completions do not overlap (one
     * processor, DISPATCH_LEVEL), so its frame assembly needs no lock */
    if (take)
        for (i = 0; i < t->NumberOfPackets && i < USB98_PACKETS; i++) {
            USBD_ISO_PACKET_DESCRIPTOR *p = &t->IsoPacket[i];
            if (!USBD_SUCCESS(p->Status)) {
                u->lost(u->ctx);
                continue;
            }
            if (p->Length == 0 || p->Length > u->iso_packet)
                continue;
            ok++;
            u->packet(u->ctx, c->buf + p->Offset, p->Length);
        }
    KeAcquireSpinLock(&u->lock, &irql);
    if (u->stop_iso || st == STATUS_CANCELLED || st == STATUS_DEVICE_NOT_CONNECTED)
        urb_idle(u, c);
    else if (NT_SUCCESS(st) || ok || ++c->errors <= MAX_ERRORS) {
        if (NT_SUCCESS(st) || ok)
            c->errors = 0;
        again = 1;
    } else {
        u->errors++;
        u->last_status = (ULONG)st;
        urb_idle(u, c);
    }
    KeReleaseSpinLock(&u->lock, irql);
    if (again)
        iso_submit(c);
    return STATUS_MORE_PROCESSING_REQUIRED;     /* the IRP is ours, reused */
}

static void urbs_free(struct usb98 *u)
{
    int i;
    for (i = 0; i < USB98_NURBS; i++) {
        if (u->x[i].irp)
            IoFreeIrp(u->x[i].irp);
        u->x[i].irp = NULL;
        free_ptr(&u->x[i].urb);
        free_ptr(&u->x[i].buf);
    }
}

long usb_iso_start(struct usb98 *u, void (*packet)(void *ctx, const unsigned char *p, unsigned long n),
                   void (*lost)(void *ctx), void *ctx)
{
    KIRQL irql;
    int i;

    if (!u->iso_pipe || !u->iso_packet)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    for (i = 0; i < USB98_NURBS; i++) {
        struct usb98_urb *c = &u->x[i];
        c->u = u;
        c->urb_size = GET_ISO_URB_SIZE(USB98_PACKETS);
        c->irp = IoAllocateIrp(u->lower->StackSize, FALSE);
        c->urb = os_alloc(c->urb_size);
        c->buf = os_alloc(USB98_PACKETS * u->iso_packet);
    }
    for (i = 0; i < USB98_NURBS; i++)
        if (!u->x[i].irp || !u->x[i].urb || !u->x[i].buf)
            break;
    if (i < USB98_NURBS) {
        urbs_free(u);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    u->packet = packet;
    u->lost = lost;
    u->ctx = ctx;
    KeAcquireSpinLock(&u->lock, &irql);
    u->stop_iso = 0;
    u->in_flight = USB98_NURBS;
    KeClearEvent(&u->idle);
    for (i = 0; i < USB98_NURBS; i++) {
        u->x[i].busy = 1;
        u->x[i].errors = 0;
    }
    KeReleaseSpinLock(&u->lock, irql);
    for (i = 0; i < USB98_NURBS; i++)
        iso_submit(&u->x[i]);
    return STATUS_SUCCESS;
}

int usb_iso_stop(struct usb98 *u)
{
    KIRQL irql;
    LARGE_INTEGER t;
    int i, tries;

    KeAcquireSpinLock(&u->lock, &irql);
    u->stop_iso = 1;
    KeReleaseSpinLock(&u->lock, irql);
    if (u->in_flight && u->iso_pipe) {
        URB r;
        memset(&r, 0, sizeof(r));
        r.UrbPipeRequest.Hdr.Length = sizeof(struct _URB_PIPE_REQUEST);
        r.UrbPipeRequest.Hdr.Function = URB_FUNCTION_ABORT_PIPE;
        r.UrbPipeRequest.PipeHandle = u->iso_pipe;
        submit_urb(u, &r);
    }
    t.QuadPart = -10000LL * 200;
    for (tries = 0; tries < 50 && u->in_flight; tries++) {
        for (i = 0; i < USB98_NURBS; i++)
            if (u->x[i].busy && u->x[i].irp)
                IoCancelIrp(u->x[i].irp);
        KeWaitForSingleObject(&u->idle, Executive, KernelMode, FALSE, &t);
    }
    if (u->in_flight)
        return 0;
    urbs_free(u);
    return 1;
}
