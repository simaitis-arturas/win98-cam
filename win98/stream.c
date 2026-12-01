/*
 * stream.c - W98CAM.SYS's Windows side: a camera as a Windows 98 SE video
 * capture device. Knows no camera type: the camera is behind cam/cam.h
 * (the driver links one, uvc/uvc_cam.c for USB Video Class cameras), its
 * USB behind usb98.h.
 *
 * A Stream Class (STREAM.SYS) minidriver with one capture pin, so that
 * Windows 98's Video for Windows mapper (VFWWDM.DRV, "Microsoft WDM Image
 * Capture") and DirectShow see it: NetMeeting, AMCAP, CAMERA.EXE.
 * docs/KS-NOTES.md has the sources for every choice below.
 *
 *  - STREAM.SYS owns the device object; this driver gets SRBs. Class
 *    synchronization is off (TurnOffSynchronization): device and stream SRBs
 *    arrive at PASSIVE_LEVEL, so USB control requests can wait.
 *  - The camera type delivers YUY2 frames (cam_frame). Each goes into the
 *    oldest waiting read, converted to what the program chose: RGB24 (any
 *    program, no codec), I420 (NetMeeting's own format) or YUY2.
 *  - Status values for DevScan go into the device's registry key
 *    (W98CAM.*, DWORDs), written at PASSIVE_LEVEL only.
 *
 * Imports: only what Win98 SE's NTKERN / HAL / USBD certainly export
 * (tools/check_imports.py) plus three STREAM.SYS functions (stream98.def).
 */
#include "usb98_dev.h"
typedef char TCHAR;                 /* mingw's ksmedia.h needs it */
#include <windef.h>
#include <ks.h>
#include <ksmedia.h>
#include <strmini.h>
#include "cam.h"
#include "yuy2.h"

#define MAX_RANGES  24
#define QMAX        16              /* waiting reads */

enum { K_RGB24, K_I420, K_YUY2 };

/* the STREAM.SYS notifications are cdecl varargs; mingw's prototypes are not */
extern VOID __cdecl dev_notify(STREAM_MINIDRIVER_DEVICE_NOTIFICATION_TYPE t, PVOID ext,
                               PHW_STREAM_REQUEST_BLOCK srb) __asm__("_StreamClassDeviceNotification");
extern VOID __cdecl strm_notify(STREAM_MINIDRIVER_STREAM_NOTIFICATION_TYPE t, PHW_STREAM_OBJECT so,
                                PHW_STREAM_REQUEST_BLOCK srb) __asm__("_StreamClassStreamNotification");

_Static_assert(sizeof(HW_INITIALIZATION_DATA) == 60, "Win98 HW_INITIALIZATION_DATA");
_Static_assert(sizeof(KS_DATARANGE_VIDEO) == 296, "KS_DATARANGE_VIDEO");
_Static_assert(sizeof(KS_FRAME_INFO) == 64, "KS_FRAME_INFO");

/* GUIDs (KS-NOTES 3.1), defined here so no GUID library is needed */
static const GUID G_TYPE_VIDEO = { 0x73646976, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };
static const GUID G_SPEC_VINFO = { 0x05589f80, 0xc356, 0x11ce, { 0xbf, 0x01, 0x00, 0xaa, 0x00, 0x55, 0x59, 0x5a } };
static const GUID G_SUB_RGB24  = { 0xe436eb7d, 0x524f, 0x11ce, { 0x9f, 0x53, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70 } };
static const GUID G_SUB_I420   = { 0x30323449, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };
static const GUID G_SUB_YUY2   = { 0x32595559, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };
static const GUID G_PIN_CAPTURE = { 0xfb6c4281, 0x0353, 0x11d1, { 0x90, 0x5f, 0x00, 0x00, 0xc0, 0xcc, 0x16, 0xba } };
static const GUID G_CATEGORIES[2] = {
    { 0x65E8773D, 0x8F56, 0x11D0, { 0xA3, 0xB9, 0x00, 0xA0, 0xC9, 0x22, 0x31, 0x96 } },    /* KSCATEGORY_CAPTURE */
    { 0x6994AD05, 0x93EF, 0x11D0, { 0xA3, 0xCC, 0x00, 0xA0, 0xC9, 0x22, 0x31, 0x96 } },    /* KSCATEGORY_VIDEO */
};
static const GUID G_PROPSET_CONNECTION = { 0x1D58C920, 0xAC9B, 0x11CF, { 0xA5, 0xD6, 0x28, 0xDB, 0x04, 0xC1, 0x00, 0x00 } };
static const GUID G_PROPSET_PROCAMP = { 0xC6E13360, 0x30AC, 0x11d0, { 0xa1, 0x8c, 0x00, 0xA0, 0xC9, 0x11, 0x89, 0x56 } };
static const GUID G_PROPTYPE_GENERAL = { 0x97E99BA0, 0xBDEA, 0x11CF, { 0xA5, 0xD6, 0x28, 0xDB, 0x04, 0xC1, 0x00, 0x00 } };
static const GUID G_PROPSET_DROPPED = { 0xC6E13344, 0x30AC, 0x11d0, { 0xa1, 0x8c, 0x00, 0xA0, 0xC9, 0x11, 0x89, 0x56 } };

static const KSTOPOLOGY topology = { 2, G_CATEGORIES, 0, NULL, 0, NULL, NULL, 0 };
static const KSPIN_MEDIUM std_medium = { { { { 0x4747B320, 0x62CE, 0x11CF, { 0xA5, 0xD6, 0x28, 0xDB, 0x04, 0xC1, 0x00, 0x00 } }, 0, 0 } } };

static const KSPROPERTY_ITEM conn_items[] = { {
    .PropertyId = KSPROPERTY_CONNECTION_ALLOCATORFRAMING, .GetSupported = TRUE,
    .MinProperty = sizeof(KSPROPERTY), .MinData = sizeof(KSALLOCATOR_FRAMING) } };
static const KSPROPERTY_ITEM drop_items[] = { {
    .PropertyId = KSPROPERTY_DROPPEDFRAMES_CURRENT, .GetSupported = TRUE,
    .MinProperty = sizeof(KSPROPERTY_DROPPEDFRAMES_CURRENT_S),
    .MinData = sizeof(KSPROPERTY_DROPPEDFRAMES_CURRENT_S) } };
static const KSPROPERTY_SET stream_props[] = {
    { &G_PROPSET_CONNECTION, 1, conn_items, 0, NULL },
    { &G_PROPSET_DROPPED, 1, drop_items, 0, NULL },
};

struct range {
    KS_DATARANGE_VIDEO r;
    int kind, size;                 /* K_*, index into info.size[] */
    unsigned w, h;
};

/* the device extension (STREAM.SYS allocates and zeroes it); the camera
 * type's state (cam_state_size bytes) follows it: x->cam */
struct dev {
    PDEVICE_OBJECT pdo;             /* the registry uses it */
    KSPIN_LOCK lock;                /* the waiting reads */
    struct usb98 usb;
    struct cam *cam;
    struct cam_info info;
    int ready;                      /* initialised: the camera type has the camera */
    /* formats */
    struct range rng[MAX_RANGES];
    PKSDATAFORMAT rptr[MAX_RANGES];
    int nrng;
    /* the capture stream */
    PHW_STREAM_OBJECT so;
    int fmt;                        /* index into rng */
    LONGLONG avg_time;              /* 100 ns per frame */
    KSSTATE state;
    int capturing;
    PHW_STREAM_REQUEST_BLOCK q[QMAX];
    int qhead, qn;
    LONGLONG picture, drops;
    int discontinuity;
    /* picture controls (brightness, ...): the camera type's, as the device
     * property set PROPSETID_VIDCAP_VIDEOPROCAMP. The ranges are the
     * camera's, read at start; KS answers "basic support" from them. */
    struct pctl {
        int ks_id;
        LONG def;
        KSPROPERTY_STEPPING_LONG step;
        KSPROPERTY_MEMBERSLIST ml[2];
        KSPROPERTY_VALUES vals;
    } pc[CAM_MAX_CONTROLS];
    KSPROPERTY_ITEM pitem[CAM_MAX_CONTROLS];
    KSPROPERTY_SET pset;
    int npc;
    ULONG step;                     /* how far starting got (DevScan) */
} __attribute__((aligned(8)));

/* --------------------------------------------------------------- helpers */

static int guid_eq(const GUID *a, const GUID *b)
{
    return RtlCompareMemory(a, b, sizeof(GUID)) == sizeof(GUID);
}

static int guid_null(const GUID *a)
{
    static const GUID z;
    return guid_eq(a, &z);
}

/* a DWORD in the device's registry key, for DevScan (PASSIVE_LEVEL) */
static void note(struct dev *x, const WCHAR *name, ULONG v)
{
    HANDLE k;
    UNICODE_STRING n;
    if (!x->pdo || !NT_SUCCESS(IoOpenDeviceRegistryKey(x->pdo, PLUGPLAY_REGKEY_DEVICE, KEY_ALL_ACCESS, &k)))
        return;
    RtlInitUnicodeString(&n, name);
    ZwSetValueKey(k, &n, 0, REG_DWORD, &v, sizeof(v));
    ZwClose(k);
}

/* the camera's capture and video interfaces, with the values DirectShow and
 * the VfW mapper look for (KsProxy as its filter, its name): what an INF's
 * AddInterface would write, so VAIOSETUP can install the driver without
 * Windows' Update Driver wizard. STREAM.SYS registers the same interfaces
 * (reference string GLOBAL) from the topology; registering is idempotent. */
static void register_interfaces(struct dev *x)
{
    static const WCHAR clsid[] = L"{17CCA71B-ECD7-11D0-B908-00A0C9223196}";   /* KsProxy */
    const WCHAR *name = (const WCHAR *)x->info.name;    /* the camera type's */
    ULONG name_size = x->info.name_bytes;
    UNICODE_STRING ref, link, v;
    HANDLE k;
    static const WCHAR *const reg_name[2] = { L"W98CAM.IntfReg0", L"W98CAM.IntfReg1" };
    static const WCHAR *const on_name[2] = { L"W98CAM.IntfOn0", L"W98CAM.IntfOn1" };
    NTSTATUS st;
    int i, done = 0;
    if (!x->pdo)
        return;
    RtlInitUnicodeString(&ref, L"GLOBAL");
    for (i = 0; i < 2; i++) {
        link.Buffer = NULL;
        st = IoRegisterDeviceInterface(x->pdo, (GUID *)&G_CATEGORIES[i], &ref, &link);
        note(x, reg_name[i], (ULONG)st);
        if (!NT_SUCCESS(st))
            continue;
        if (NT_SUCCESS(IoOpenDeviceInterfaceRegistryKey(&link, KEY_ALL_ACCESS, &k))) {
            RtlInitUnicodeString(&v, L"CLSID");
            ZwSetValueKey(k, &v, 0, REG_SZ, (PVOID)clsid, sizeof(clsid));
            RtlInitUnicodeString(&v, L"FriendlyName");
            ZwSetValueKey(k, &v, 0, REG_SZ, (PVOID)name, name_size);
            ZwClose(k);
            done++;
        }
        note(x, on_name[i], (ULONG)IoSetDeviceInterfaceState(&link, TRUE));
        if (link.Buffer)
            ExFreePool(link.Buffer);
    }
    note(x, L"W98CAM.Interfaces", (ULONG)done);
}

static void note_counters(struct dev *x)
{
    unsigned long good = 0, bad = 0;
    if (x->ready)
        cam_counters(x->cam, &good, &bad);
    note(x, L"W98CAM.Step", x->step);
    note(x, L"W98CAM.Status", x->usb.last_status);
    note(x, L"W98CAM.Frames", good);
    note(x, L"W98CAM.BadFrames", bad);
    note(x, L"W98CAM.Dropped", (ULONG)x->drops);
    note(x, L"W98CAM.UsbErrors", x->usb.errors);
}

/* ----------------------------------------------------------------- formats */

static unsigned image_size(int kind, unsigned w, unsigned h)
{
    return kind == K_RGB24 ? yuy2_rgb24_size(w, h) : kind == K_I420 ? yuy2_i420_size(w, h) : w * h * 2;
}

/* sizes in the order programs see them: the first is the default */
static int size_rank(unsigned w, unsigned h)
{
    static const unsigned pref[][2] = { { 320, 240 }, { 176, 144 }, { 160, 120 }, { 352, 288 }, { 640, 480 } };
    int i;
    for (i = 0; i < 5; i++)
        if (pref[i][0] == w && pref[i][1] == h)
            return i;
    return 5;
}

static void add_range(struct dev *x, int kind, int si)
{
    const struct cam_size *f = &x->info.size[si];
    struct range *g = &x->rng[x->nrng];
    KS_DATARANGE_VIDEO *r = &g->r;
    unsigned w = f->w, h = f->h, size = image_size(kind, w, h);
    LONGLONG avg = f->interval, fastest = f->fastest;

    if (x->nrng >= MAX_RANGES)
        return;
    memset(r, 0, sizeof(*r));
    r->DataRange.FormatSize = sizeof(KS_DATARANGE_VIDEO);
    r->DataRange.SampleSize = size;
    r->DataRange.MajorFormat = G_TYPE_VIDEO;
    r->DataRange.SubFormat = kind == K_RGB24 ? G_SUB_RGB24 : kind == K_I420 ? G_SUB_I420 : G_SUB_YUY2;
    r->DataRange.Specifier = G_SPEC_VINFO;
    r->bFixedSizeSamples = TRUE;
    r->bTemporalCompression = FALSE;
    r->StreamDescriptionFlags = KS_VIDEOSTREAM_CAPTURE;
    r->MemoryAllocationFlags = 0;
    r->ConfigCaps.guid = G_SPEC_VINFO;
    r->ConfigCaps.VideoStandard = 0;    /* KS_AnalogVideo_None */
    r->ConfigCaps.InputSize.cx = r->ConfigCaps.MinCroppingSize.cx = r->ConfigCaps.MaxCroppingSize.cx = w;
    r->ConfigCaps.InputSize.cy = r->ConfigCaps.MinCroppingSize.cy = r->ConfigCaps.MaxCroppingSize.cy = h;
    r->ConfigCaps.CropGranularityX = r->ConfigCaps.CropGranularityY = 1;
    r->ConfigCaps.CropAlignX = r->ConfigCaps.CropAlignY = 1;
    r->ConfigCaps.MinOutputSize.cx = r->ConfigCaps.MaxOutputSize.cx = w;
    r->ConfigCaps.MinOutputSize.cy = r->ConfigCaps.MaxOutputSize.cy = h;
    r->ConfigCaps.OutputGranularityX = r->ConfigCaps.OutputGranularityY = 1;
    r->ConfigCaps.MinFrameInterval = fastest;
    r->ConfigCaps.MaxFrameInterval = 10000000;          /* 1 a second */
    r->ConfigCaps.MinBitsPerSecond = (LONG)(size * 8);
    r->ConfigCaps.MaxBitsPerSecond = (LONG)(size * 8 * (10000000 / fastest));
    r->VideoInfoHeader.dwBitRate = (DWORD)(size * 8 * (10000000 / avg));
    r->VideoInfoHeader.AvgTimePerFrame = avg;
    r->VideoInfoHeader.bmiHeader.biSize = sizeof(KS_BITMAPINFOHEADER);
    r->VideoInfoHeader.bmiHeader.biWidth = (LONG)w;
    r->VideoInfoHeader.bmiHeader.biHeight = (LONG)h;
    r->VideoInfoHeader.bmiHeader.biPlanes = 1;
    r->VideoInfoHeader.bmiHeader.biBitCount = kind == K_RGB24 ? 24 : kind == K_I420 ? 12 : 16;
    r->VideoInfoHeader.bmiHeader.biCompression = kind == K_RGB24 ? 0 /* BI_RGB */
                                               : kind == K_I420 ? 0x30323449u : 0x32595559u;
    r->VideoInfoHeader.bmiHeader.biSizeImage = size;
    g->kind = kind;
    g->size = si;
    g->w = w;
    g->h = h;
    x->rptr[x->nrng] = &r->DataRange;
    x->nrng++;
}

/* RGB24 at every YUY2 size, then I420, then YUY2 */
static void build_ranges(struct dev *x)
{
    int order[CAM_MAX_SIZES], n = 0, i, j, kind;
    const struct cam_size *s = x->info.size;
    for (i = 0; i < x->info.nsizes; i++)
        order[n++] = i;
    for (i = 1; i < n; i++)             /* by rank, stable */
        for (j = i; j > 0 && size_rank(s[order[j]].w, s[order[j]].h) < size_rank(s[order[j - 1]].w, s[order[j - 1]].h);
             j--) {
            int t = order[j];
            order[j] = order[j - 1];
            order[j - 1] = t;
        }
    x->nrng = 0;
    for (kind = K_RGB24; kind <= K_YUY2; kind++)
        for (i = 0; i < n; i++)
            add_range(x, kind, order[i]);
}

/* the range a format (KS_DATAFORMAT_VIDEOINFOHEADER) asks for, or -1 */
static int find_format(struct dev *x, PKSDATAFORMAT f)
{
    const KS_VIDEOINFOHEADER *v;
    LONG w, h;
    int i;
    if (!f || f->FormatSize < sizeof(KS_DATAFORMAT_VIDEOINFOHEADER) || !guid_eq(&f->Specifier, &G_SPEC_VINFO))
        return -1;
    v = &((KS_DATAFORMAT_VIDEOINFOHEADER *)f)->VideoInfoHeader;
    w = v->bmiHeader.biWidth;
    h = v->bmiHeader.biHeight < 0 ? -v->bmiHeader.biHeight : v->bmiHeader.biHeight;
    for (i = 0; i < x->nrng; i++)
        if (guid_eq(&f->MajorFormat, &x->rng[i].r.DataRange.MajorFormat) &&
            guid_eq(&f->SubFormat, &x->rng[i].r.DataRange.SubFormat) &&
            (ULONG)w == x->rng[i].w && (ULONG)h == x->rng[i].h)
            return i;
    return -1;
}

static void use_format(struct dev *x, int i, PKSDATAFORMAT f)
{
    const struct range *g = &x->rng[i];
    LONGLONG avg = g->r.VideoInfoHeader.AvgTimePerFrame;
    if (f) {
        LONGLONG want = ((KS_DATAFORMAT_VIDEOINFOHEADER *)f)->VideoInfoHeader.AvgTimePerFrame;
        if (want >= g->r.ConfigCaps.MinFrameInterval && want <= g->r.ConfigCaps.MaxFrameInterval)
            avg = want;
    }
    x->fmt = i;
    x->avg_time = avg;
}

/* SRB_GET_DATA_INTERSECTION (TESTCAP AdapterFormatFromRange, lenient on the size) */
static void intersect(struct dev *x, PHW_STREAM_REQUEST_BLOCK srb)
{
    PSTREAM_DATA_INTERSECT_INFO ii = srb->CommandData.IntersectInfo;
    PKSDATARANGE dr = ii->DataRange;
    ULONG need = sizeof(KS_DATAFORMAT_VIDEOINFOHEADER);
    KS_DATAFORMAT_VIDEOINFOHEADER *out;
    const struct range *g = NULL;
    int i;

    srb->Status = STATUS_NO_MATCH;
    if (ii->StreamNumber != 0)
        return;
    for (i = 0; i < x->nrng && !g; i++) {
        const KSDATARANGE *o = &x->rng[i].r.DataRange;
        if (!guid_null(&dr->MajorFormat) && !guid_eq(&dr->MajorFormat, &o->MajorFormat))
            continue;
        if (!guid_null(&dr->SubFormat) && !guid_eq(&dr->SubFormat, &o->SubFormat))
            continue;
        if (!guid_null(&dr->Specifier) && !guid_eq(&dr->Specifier, &o->Specifier))
            continue;
        if (guid_eq(&dr->Specifier, &G_SPEC_VINFO) && dr->FormatSize >= sizeof(KS_DATARANGE_VIDEO)) {
            const KS_BITMAPINFOHEADER *b = &((KS_DATARANGE_VIDEO *)dr)->VideoInfoHeader.bmiHeader;
            LONG h = b->biHeight < 0 ? -b->biHeight : b->biHeight;
            if (b->biWidth && h && ((ULONG)b->biWidth != x->rng[i].w || (ULONG)h != x->rng[i].h))
                continue;
        }
        g = &x->rng[i];
    }
    if (!g)
        return;
    if (ii->SizeOfDataFormatBuffer == sizeof(ULONG)) {
        *(ULONG *)ii->DataFormatBuffer = need;
        srb->ActualBytesTransferred = sizeof(ULONG);
        srb->Status = STATUS_SUCCESS;
        return;
    }
    if (ii->SizeOfDataFormatBuffer < need) {
        srb->Status = STATUS_BUFFER_TOO_SMALL;
        return;
    }
    out = ii->DataFormatBuffer;
    memset(out, 0, need);
    memcpy(&out->DataFormat, &g->r.DataRange, sizeof(KSDATARANGE));
    out->DataFormat.FormatSize = need;
    out->DataFormat.SampleSize = g->r.DataRange.SampleSize;
    out->VideoInfoHeader = g->r.VideoInfoHeader;
    if (guid_eq(&dr->Specifier, &G_SPEC_VINFO) && dr->FormatSize >= sizeof(KS_DATARANGE_VIDEO)) {
        LONGLONG want = ((KS_DATARANGE_VIDEO *)dr)->VideoInfoHeader.AvgTimePerFrame;
        if (want >= g->r.ConfigCaps.MinFrameInterval && want <= g->r.ConfigCaps.MaxFrameInterval)
            out->VideoInfoHeader.AvgTimePerFrame = want;
    }
    srb->ActualBytesTransferred = need;
    srb->Status = STATUS_SUCCESS;
}

/* ------------------------------------------------------------ the frames */

/* a finished frame into a waiting read (any IRQL up to DISPATCH) */
static void fill_read(struct dev *x, PHW_STREAM_REQUEST_BLOCK srb, const unsigned char *yuy2)
{
    PKSSTREAM_HEADER h = srb->CommandData.DataBufferArray;
    PKS_FRAME_INFO fi = (PKS_FRAME_INFO)(h + 1);
    const struct range *g = &x->rng[x->fmt];
    ULONG size = g->r.DataRange.SampleSize;

    srb->Status = STATUS_SUCCESS;
    if (!h->Data || h->FrameExtent < size) {
        h->DataUsed = 0;
        srb->Status = STATUS_BUFFER_TOO_SMALL;
    } else {
        if (g->kind == K_RGB24)
            yuy2_to_rgb24(yuy2, g->w, g->h, h->Data);
        else if (g->kind == K_I420)
            yuy2_to_i420(yuy2, g->w, g->h, h->Data);
        else
            memcpy(h->Data, yuy2, size);
        h->DataUsed = size;
    }
    x->picture++;
    h->Duration = x->avg_time;
    h->PresentationTime.Time = 0;
    h->PresentationTime.Numerator = h->PresentationTime.Denominator = 1;
    h->OptionsFlags = KSSTREAM_HEADER_OPTIONSF_SPLICEPOINT |
                      (x->discontinuity ? KSSTREAM_HEADER_OPTIONSF_DATADISCONTINUITY : 0);
    x->discontinuity = 0;
    if (fi->ExtendedHeaderSize >= FIELD_OFFSET(KS_FRAME_INFO, hDirectDraw)) {
        fi->dwFrameFlags = KS_VIDEO_FLAG_FRAME;
        fi->PictureNumber = x->picture;
        fi->DropCount = x->drops;
    }
}

/* a finished frame from the camera type (DISPATCH_LEVEL): into the oldest
 * waiting read while running */
void cam_frame(void *owner, const unsigned char *yuy2)
{
    struct dev *x = owner;
    PHW_STREAM_REQUEST_BLOCK srb = NULL;
    KIRQL irql;

    KeAcquireSpinLock(&x->lock, &irql);
    if (x->state == KSSTATE_RUN) {
        if (!x->qn) {                       /* nobody waiting */
            x->drops++;
            x->discontinuity = 1;
        } else {
            srb = x->q[x->qhead];
            x->qhead = (x->qhead + 1) % QMAX;
            x->qn--;
        }
    }
    KeReleaseSpinLock(&x->lock, irql);
    /* the camera type keeps this frame until its next one ends */
    if (srb) {
        fill_read(x, srb, yuy2);
        strm_notify(StreamRequestComplete, srb->StreamObject, srb);
    }
}

/* complete every waiting read (stop, close): nothing in them */
static void flush_reads(struct dev *x, NTSTATUS st)
{
    PHW_STREAM_REQUEST_BLOCK srb;
    KIRQL irql;
    for (;;) {
        KeAcquireSpinLock(&x->lock, &irql);
        srb = NULL;
        if (x->qn) {
            srb = x->q[x->qhead];
            x->qhead = (x->qhead + 1) % QMAX;
            x->qn--;
        }
        KeReleaseSpinLock(&x->lock, irql);
        if (!srb)
            return;
        srb->CommandData.DataBufferArray->DataUsed = 0;
        srb->Status = st;
        strm_notify(StreamRequestComplete, srb->StreamObject, srb);
    }
}

/* PASSIVE_LEVEL: stop streaming and wait until every transfer is back */
static void capture_stop(struct dev *x)
{
    if (!x->capturing)
        return;
    cam_stop(x->cam);
    x->capturing = 0;
    note_counters(x);
}

/* PASSIVE_LEVEL: the chosen size, at the chosen frame interval */
static NTSTATUS capture_start(struct dev *x)
{
    NTSTATUS st;
    if (x->capturing)
        return STATUS_SUCCESS;
    st = (NTSTATUS)cam_start(x->cam, x->rng[x->fmt].size, x->avg_time, &x->step);
    if (NT_SUCCESS(st))
        x->capturing = 1;
    return st;
}

/* ------------------------------------------------------- stream requests */

static VOID STREAMAPI rx_data(PHW_STREAM_REQUEST_BLOCK srb)
{
    struct dev *x = srb->HwDeviceExtension;
    KIRQL irql;
    int queued = 0;

    if (srb->Command != SRB_READ_DATA) {
        srb->Status = STATUS_NOT_IMPLEMENTED;
        strm_notify(StreamRequestComplete, srb->StreamObject, srb);
        return;
    }
    srb->Status = STATUS_SUCCESS;
    KeAcquireSpinLock(&x->lock, &irql);
    if (x->state != KSSTATE_STOP && x->qn < QMAX && srb->NumberOfBuffers >= 1) {
        x->q[(x->qhead + x->qn) % QMAX] = srb;
        x->qn++;
        queued = 1;
    }
    KeReleaseSpinLock(&x->lock, irql);
    if (!queued) {
        srb->CommandData.DataBufferArray->DataUsed = 0;
        strm_notify(StreamRequestComplete, srb->StreamObject, srb);
    }
}

static void get_property(struct dev *x, PHW_STREAM_REQUEST_BLOCK srb)
{
    PSTREAM_PROPERTY_DESCRIPTOR pd = srb->CommandData.PropertyInfo;
    ULONG id = pd->Property->Id;
    srb->Status = STATUS_NOT_IMPLEMENTED;
    if (pd->PropertySetID == 0 && id == KSPROPERTY_CONNECTION_ALLOCATORFRAMING &&
        pd->PropertyOutputSize >= sizeof(KSALLOCATOR_FRAMING)) {
        KSALLOCATOR_FRAMING *f = pd->PropertyInfo;
        f->RequirementsFlags = KSALLOCATOR_REQUIREMENTF_SYSTEM_MEMORY | KSALLOCATOR_REQUIREMENTF_INPLACE_MODIFIER |
                               KSALLOCATOR_REQUIREMENTF_PREFERENCES_ONLY;
        f->PoolType = PagedPool;
        f->Frames = 3;
        f->FrameSize = x->rng[x->fmt].r.DataRange.SampleSize;
        f->FileAlignment = 0;
        f->Reserved = 0;
        srb->ActualBytesTransferred = sizeof(KSALLOCATOR_FRAMING);
        srb->Status = STATUS_SUCCESS;
    } else if (pd->PropertySetID == 1 && id == KSPROPERTY_DROPPEDFRAMES_CURRENT &&
               pd->PropertyOutputSize >= sizeof(KSPROPERTY_DROPPEDFRAMES_CURRENT_S)) {
        KSPROPERTY_DROPPEDFRAMES_CURRENT_S *d = pd->PropertyInfo;
        d->PictureNumber = x->picture;
        d->DropCount = x->drops;
        d->AverageFrameSize = x->rng[x->fmt].r.DataRange.SampleSize;
        srb->ActualBytesTransferred = sizeof(KSPROPERTY_DROPPEDFRAMES_CURRENT_S);
        srb->Status = STATUS_SUCCESS;
    }
}

static NTSTATUS set_state(struct dev *x, KSSTATE s)
{
    NTSTATUS st = STATUS_SUCCESS;
    if (s == KSSTATE_STOP) {
        capture_stop(x);
        x->state = KSSTATE_STOP;
        flush_reads(x, STATUS_SUCCESS);
        return st;
    }
    if (x->state == KSSTATE_STOP) {         /* STOP -> ACQUIRE / PAUSE / RUN: start the camera */
        x->picture = x->drops = 0;
        x->discontinuity = 0;
        st = capture_start(x);
        note_counters(x);
        if (!NT_SUCCESS(st))
            return st;
    }
    x->state = s;
    return st;
}

static VOID STREAMAPI rx_control(PHW_STREAM_REQUEST_BLOCK srb)
{
    struct dev *x = srb->HwDeviceExtension;
    int i;
    srb->Status = STATUS_SUCCESS;
    switch (srb->Command) {
    case SRB_SET_STREAM_STATE:
        srb->Status = set_state(x, srb->CommandData.StreamState);
        break;
    case SRB_GET_STREAM_STATE:
        srb->CommandData.StreamState = x->state;
        srb->ActualBytesTransferred = sizeof(KSSTATE);
        if (x->state == KSSTATE_PAUSE)
            srb->Status = STATUS_NO_DATA_DETECTED;      /* a live source: no frames while paused */
        break;
    case SRB_GET_STREAM_PROPERTY:
        get_property(x, srb);
        break;
    case SRB_SET_STREAM_PROPERTY:
        srb->Status = STATUS_NOT_IMPLEMENTED;
        break;
    case SRB_PROPOSE_DATA_FORMAT:
        if (find_format(x, srb->CommandData.OpenFormat) < 0)
            srb->Status = STATUS_NO_MATCH;
        break;
    case SRB_SET_DATA_FORMAT:
        i = find_format(x, srb->CommandData.OpenFormat);
        if (i < 0)
            srb->Status = STATUS_NO_MATCH;
        else if (x->state != KSSTATE_STOP)
            srb->Status = STATUS_INVALID_DEVICE_STATE;
        else
            use_format(x, i, srb->CommandData.OpenFormat);
        break;
    case SRB_INDICATE_MASTER_CLOCK:
        break;                              /* frames are sent untimed */
    default:
        srb->Status = STATUS_NOT_IMPLEMENTED;
        break;
    }
    strm_notify(StreamRequestComplete, srb->StreamObject, srb);
}

/* ------------------------------------------------------ picture controls */

static void ctl_name(WCHAR *n, int ks_id)
{
    static const WCHAR base[] = L"W98CAM.ProcAmp";
    int i;
    for (i = 0; base[i]; i++)
        n[i] = base[i];
    n[i++] = (WCHAR)(L'0' + ks_id / 10);
    n[i++] = (WCHAR)(L'0' + ks_id % 10);
    n[i] = 0;
}

/* the value a program set last time (kept in the device's registry key) */
static int ctl_saved(struct dev *x, int ks_id, LONG *v)
{
    HANDLE k;
    UNICODE_STRING n;
    WCHAR name[24];
    union { KEY_VALUE_PARTIAL_INFORMATION i; UCHAR b[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + 8]; } info;
    ULONG got = 0;
    int ok = 0;
    if (!x->pdo || !NT_SUCCESS(IoOpenDeviceRegistryKey(x->pdo, PLUGPLAY_REGKEY_DEVICE, KEY_READ, &k)))
        return 0;
    ctl_name(name, ks_id);
    RtlInitUnicodeString(&n, name);
    if (NT_SUCCESS(ZwQueryValueKey(k, &n, KeyValuePartialInformation, &info, sizeof(info), &got)) &&
        info.i.Type == REG_DWORD && info.i.DataLength == 4) {
        memcpy(v, info.i.Data, 4);
        ok = 1;
    }
    ZwClose(k);
    return ok;
}

static void ctl_save(struct dev *x, int ks_id, LONG v)
{
    WCHAR name[24];
    ctl_name(name, ks_id);
    note(x, name, (ULONG)v);
}

/* PASSIVE_LEVEL, at start: the property set from the camera type's controls
 * and their ranges, and the values programs set before */
static void setup_controls(struct dev *x)
{
    int i;
    x->npc = 0;
    for (i = 0; i < x->info.ncontrols && i < CAM_MAX_CONTROLS; i++) {
        const struct cam_control *k = &x->info.control[i];
        struct pctl *c = &x->pc[x->npc];
        KSPROPERTY_ITEM *it = &x->pitem[x->npc];
        long v;
        memset(c, 0, sizeof(*c));
        c->ks_id = k->ks_id;
        c->def = k->def;
        c->step.SteppingDelta = (ULONG)k->step;
        c->step.Bounds.SignedMinimum = k->min;
        c->step.Bounds.SignedMaximum = k->max;
        c->ml[0].MembersHeader.MembersFlags = KSPROPERTY_MEMBER_RANGES;
        c->ml[0].MembersHeader.MembersSize = sizeof(c->step);
        c->ml[0].MembersHeader.MembersCount = 1;
        c->ml[0].Members = &c->step;
        c->ml[1].MembersHeader.MembersFlags = KSPROPERTY_MEMBER_VALUES;
        c->ml[1].MembersHeader.MembersSize = sizeof(c->def);
        c->ml[1].MembersHeader.MembersCount = 1;
        c->ml[1].MembersHeader.Flags = KSPROPERTY_MEMBER_FLAG_DEFAULT;
        c->ml[1].Members = &c->def;
        c->vals.PropTypeSet.Set = G_PROPTYPE_GENERAL;
        c->vals.PropTypeSet.Id = 3;             /* VT_I4 */
        c->vals.MembersListCount = 2;
        c->vals.MembersList = c->ml;
        memset(it, 0, sizeof(*it));
        it->PropertyId = (ULONG)k->ks_id;
        it->GetSupported = TRUE;
        it->SetSupported = TRUE;
        it->MinProperty = sizeof(KSPROPERTY_VIDEOPROCAMP_S);
        it->MinData = sizeof(KSPROPERTY_VIDEOPROCAMP_S);
        it->Values = &c->vals;
        if (ctl_saved(x, k->ks_id, (LONG *)&v) && v >= k->min && v <= k->max)
            cam_ctl(x->cam, 1, k->ks_id, &v);
        x->npc++;
    }
    x->pset.Set = &G_PROPSET_PROCAMP;
    x->pset.PropertiesCount = (ULONG)x->npc;
    x->pset.PropertyItem = x->pitem;
    note(x, L"W98CAM.Controls", (ULONG)x->npc);
}

/* SRB_GET/SET_DEVICE_PROPERTY: a picture control (PASSIVE_LEVEL) */
static void device_property(struct dev *x, PHW_STREAM_REQUEST_BLOCK srb, int set)
{
    PSTREAM_PROPERTY_DESCRIPTOR pd = srb->CommandData.PropertyInfo;
    PKSPROPERTY_VIDEOPROCAMP_S d = pd->PropertyInfo;
    struct pctl *c = NULL;
    long v;
    int i;
    for (i = 0; pd->PropertySetID == 0 && i < x->npc; i++)
        if ((ULONG)x->pc[i].ks_id == pd->Property->Id)
            c = &x->pc[i];
    if (!c || !x->ready) {
        srb->Status = STATUS_NOT_IMPLEMENTED;
        return;
    }
    if (!set && pd->PropertyOutputSize < sizeof(*d)) {   /* KS checks MinProperty / MinData too */
        srb->Status = STATUS_BUFFER_TOO_SMALL;
        return;
    }
    if (set) {
        v = d->Value;
        if (v < c->step.Bounds.SignedMinimum)
            v = c->step.Bounds.SignedMinimum;
        if (v > c->step.Bounds.SignedMaximum)
            v = c->step.Bounds.SignedMaximum;
        srb->Status = (NTSTATUS)cam_ctl(x->cam, 1, c->ks_id, &v);
        if (NT_SUCCESS(srb->Status))
            ctl_save(x, c->ks_id, v);
        return;
    }
    srb->Status = (NTSTATUS)cam_ctl(x->cam, 0, c->ks_id, &v);
    if (!NT_SUCCESS(srb->Status))
        return;
    d->Value = v;
    d->Flags = KSPROPERTY_VIDEOPROCAMP_FLAGS_MANUAL;
    d->Capabilities = KSPROPERTY_VIDEOPROCAMP_FLAGS_MANUAL;
    srb->ActualBytesTransferred = sizeof(*d);
}

/* ------------------------------------------------------- device requests */

static void stream_info(struct dev *x, PHW_STREAM_REQUEST_BLOCK srb)
{
    PHW_STREAM_DESCRIPTOR d = srb->CommandData.StreamBuffer;
    PHW_STREAM_INFORMATION si = &d->StreamInfo;
    memset(&d->StreamHeader, 0, sizeof(d->StreamHeader));
    d->StreamHeader.NumberOfStreams = 1;
    d->StreamHeader.SizeOfHwStreamInformation = sizeof(HW_STREAM_INFORMATION);
    d->StreamHeader.Topology = (PKSTOPOLOGY)&topology;
    if (x->npc) {
        d->StreamHeader.NumDevPropArrayEntries = 1;
        d->StreamHeader.DevicePropertiesArray = &x->pset;
    }
    memset(si, 0, sizeof(*si));
    si->NumberOfPossibleInstances = 1;
    si->DataFlow = KSPIN_DATAFLOW_OUT;
    si->DataAccessible = TRUE;
    si->NumberOfFormatArrayEntries = (ULONG)x->nrng;
    si->StreamFormatsArray = x->rptr;
    si->NumStreamPropArrayEntries = 2;
    si->StreamPropertiesArray = (PKSPROPERTY_SET)stream_props;
    si->Category = (GUID *)&G_PIN_CAPTURE;
    si->Name = (GUID *)&G_PIN_CAPTURE;
    si->MediumsCount = 1;
    si->Mediums = (PKSPIN_MEDIUM)&std_medium;
    si->BridgeStream = FALSE;
    srb->ActualBytesTransferred = sizeof(HW_STREAM_HEADER) + sizeof(HW_STREAM_INFORMATION);
}

static void open_stream(struct dev *x, PHW_STREAM_REQUEST_BLOCK srb)
{
    PHW_STREAM_OBJECT so = srb->StreamObject;
    int i = find_format(x, srb->CommandData.OpenFormat);
    if (so->StreamNumber != 0 || x->so) {
        srb->Status = STATUS_INVALID_PARAMETER;
        return;
    }
    if (i < 0) {
        srb->Status = STATUS_NO_MATCH;
        return;
    }
    use_format(x, i, srb->CommandData.OpenFormat);
    so->ReceiveDataPacket = rx_data;
    so->ReceiveControlPacket = rx_control;
    so->HwClockObject.HwClockFunction = NULL;
    so->HwClockObject.ClockSupportFlags = 0;
    so->Dma = FALSE;
    so->Pio = TRUE;                 /* buffers mapped to system addresses */
    so->StreamHeaderMediaSpecific = sizeof(KS_FRAME_INFO);
    so->StreamHeaderWorkspace = 0;
    so->Allocator = FALSE;
    so->HwEventRoutine = NULL;
    x->so = so;
    x->state = KSSTATE_STOP;
    x->qhead = x->qn = 0;
    note(x, L"W98CAM.Format", (ULONG)i);
}

static void close_stream(struct dev *x)
{
    capture_stop(x);
    x->state = KSSTATE_STOP;
    flush_reads(x, STATUS_CANCELLED);
    x->so = NULL;
}

static NTSTATUS init_device(struct dev *x, PPORT_CONFIGURATION_INFORMATION ci)
{
    NTSTATUS st;
    x->pdo = ci->RealPhysicalDeviceObject;
    x->cam = (struct cam *)(x + 1);
    KeInitializeSpinLock(&x->lock);
    x->state = KSSTATE_STOP;
    ci->StreamDescriptorSize = sizeof(HW_STREAM_HEADER) + sizeof(HW_STREAM_INFORMATION);
    /* URBs go to the top of the stack under STREAM.SYS */
    st = usb_open(&x->usb, ci->PhysicalDeviceObject, &x->step);
    if (NT_SUCCESS(st))
        st = (NTSTATUS)cam_attach(x->cam, &x->usb, x, &x->info, &x->step);
    if (NT_SUCCESS(st)) {
        build_ranges(x);
        if (!x->nrng) {
            x->step = 12;                           /* no YUY2 picture size */
            st = STATUS_DEVICE_CONFIGURATION_ERROR;
        } else {
            use_format(x, 0, NULL);
            setup_controls(x);
            x->ready = 1;
        }
    }
    x->usb.last_status = (ULONG)st;
    note(x, L"W98CAM.Version", 0x00020000);         /* 2.0: stream class */
    note(x, L"W98CAM.Formats", (ULONG)x->nrng);
    note_counters(x);
    return st;
}

static VOID STREAMAPI rx_device(PHW_STREAM_REQUEST_BLOCK srb)
{
    struct dev *x = srb->HwDeviceExtension;
    srb->Status = STATUS_SUCCESS;
    switch (srb->Command) {
    case SRB_INITIALIZE_DEVICE:
        x = srb->CommandData.ConfigInfo->HwDeviceExtension;
        srb->Status = init_device(x, srb->CommandData.ConfigInfo);
        break;
    case SRB_GET_STREAM_INFO:
        stream_info(x, srb);
        break;
    case SRB_OPEN_STREAM:
        open_stream(x, srb);
        break;
    case SRB_CLOSE_STREAM:
        close_stream(x);
        break;
    case SRB_GET_DATA_INTERSECTION:
        intersect(x, srb);
        break;
    case SRB_UNINITIALIZE_DEVICE:
        if (x->so)
            close_stream(x);
        usb_close(&x->usb);
        x->ready = 0;
        break;
    case SRB_CHANGE_POWER_STATE:
        if (srb->CommandData.DeviceState == PowerDeviceD3 && x->capturing)
            capture_stop(x);                        /* the next RUN starts it again */
        break;
    case SRB_GET_DEVICE_PROPERTY:
        device_property(x, srb, 0);
        break;
    case SRB_SET_DEVICE_PROPERTY:
        device_property(x, srb, 1);
        break;
    case SRB_INITIALIZATION_COMPLETE:
        if (x->ready)
            register_interfaces(x);
        break;
    case SRB_PAGING_OUT_DRIVER:
    case SRB_OPEN_DEVICE_INSTANCE:
    case SRB_CLOSE_DEVICE_INSTANCE:
        break;
    default:
        srb->Status = STATUS_NOT_IMPLEMENTED;
        break;
    }
    dev_notify(DeviceRequestComplete, srb->HwDeviceExtension, srb);
}

/* DISPATCH_LEVEL: a waiting read is cancelled (the program closed, ...) */
static VOID STREAMAPI cancel_packet(PHW_STREAM_REQUEST_BLOCK srb)
{
    struct dev *x = srb->HwDeviceExtension;
    KIRQL irql;
    int i, found = 0;
    KeAcquireSpinLock(&x->lock, &irql);
    for (i = 0; i < x->qn; i++) {
        int at = (x->qhead + i) % QMAX;
        if (x->q[at] == srb) {
            for (; i < x->qn - 1; i++)
                x->q[(x->qhead + i) % QMAX] = x->q[(x->qhead + i + 1) % QMAX];
            x->qn--;
            found = 1;
            break;
        }
    }
    KeReleaseSpinLock(&x->lock, irql);
    if (!found)
        return;                     /* being filled right now: it completes by itself */
    srb->CommandData.DataBufferArray->DataUsed = 0;
    srb->Status = STATUS_CANCELLED;
    strm_notify(StreamRequestComplete, srb->StreamObject, srb);
}

/* reads may wait as long as the program pauses: keep them */
static VOID STREAMAPI timeout_packet(PHW_STREAM_REQUEST_BLOCK srb)
{
    srb->TimeoutCounter = srb->TimeoutOriginal;
}

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT drv, PUNICODE_STRING path)
{
    HW_INITIALIZATION_DATA hw;
    memset(&hw, 0, sizeof(hw));
    hw.HwInitializationDataSize = sizeof(hw);       /* 60: the Windows 98 / 2000 layout */
    hw.HwInterrupt = NULL;
    hw.HwReceivePacket = rx_device;
    hw.HwCancelPacket = cancel_packet;
    hw.HwRequestTimeoutHandler = timeout_packet;
    hw.DeviceExtensionSize = sizeof(struct dev) + cam_state_size;
    hw.PerRequestExtensionSize = 0;
    hw.FilterInstanceExtensionSize = 0;
    hw.PerStreamExtensionSize = 0;
    hw.BusMasterDMA = FALSE;
    hw.Dma24BitAddresses = FALSE;
    hw.BufferAlignment = 3;
    hw.DmaBufferSize = 0;
    hw.TurnOffSynchronization = TRUE;               /* USB: requests at PASSIVE_LEVEL, can wait */
    return StreamClassRegisterAdapter(drv, path, &hw);
}
