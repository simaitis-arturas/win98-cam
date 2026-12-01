# KS-NOTES: turning W98CAM.SYS into a Stream Class (STREAM.SYS) video capture minidriver for Windows 98 SE

Goal: make the Chicony UVC camera (USB\VID_04F2&PID_B172, YUY2 only, 640x480 / 320x240 / 176x144 / 160x120)
visible to Video for Windows programs (NetMeeting 3.01, AMCAP, capCreateCaptureWindow) through
Windows 98's VfW-to-WDM mapper (VFWWDM.DRV + VFWWDM32.DLL).

Markers used below:
- **[C]** confirmed by the cited source (quoted or read directly).
- **[I]** inferred from cited evidence; reasoning given.
- **[U]** unconfirmed; must be checked on the VAIO.

Research date: 2026-11-23. "DDK" mirrors used: the Windows Server 2003 DDK 3790.1830 and WDK 7600 trees in
https://github.com/0x25bit/Labs (official public DDK samples/headers/libs, not leaked OS source).

---

## 1. What Windows 98 SE ships, and what a Win98 camera INF contains

### 1.1 Files

| File | Where it lives on Win98 media | Notes |
|---|---|---|
| STREAM.SYS | `WIN98\DRIVER23.CAB` | stream class driver [C] (S2). Win98 Resource Kit: "The Streaming Class Driver (file name Stream.sys)" [C] (S1) |
| KS.SYS | `DRIVER22.CAB` | [C] (S2) |
| KSUSER.DLL | `DRIVER14.CAB` | [C] (S2) |
| KSPROXY.AX, KSCLOCKF.AX, KSDATA.AX, KSINTERF.AX, KSWDMCAP.AX, KSXBAR.AX, KSTVTUNE.AX, KSVPINTF.AX | `DRIVER11.CAB` | [C] (S2) |
| VFWWDM.DRV (16-bit VfW driver) | `DRIVER19.CAB` | [C] (S2) |
| VFWWDM32.DLL (32-bit helper) | `DRIVER16.CAB` | [C] (S2) |
| USBCAMD.SYS, USBINTEL.SYS, SONYDCAM.SYS | `DRIVER23.CAB` | Win98 ships USBCAMD and the Intel USB camera minidriver inbox [C] (S2) |
| MSYUV.DLL, IYUV_32.DLL | `DRIVER14.CAB` | VCM codecs (packed YUV->RGB; Intel IYUV) [C] (S2, S32) |
| MSH261.DRV, MSH263.DRV | `WIN98_57.CAB` | NetMeeting H.261/H.263 VCM codecs [C] (S2) |
| KS.INF, KSCAPTUR.INF, KSFILTER.INF, VIDCAP.INF, IMAGE.INF | `PRECOPY2.CAB` | [C] (S2) |

The CAB listing (S2) does not say whether it is 98 or 98 SE; the same set shipped in 98 SE [I]. The KS
history is old: the Win95 OSR2.1 USB supplement already shipped USBCAMD.SYS, VFWWDM.DRV, VFWWDM32.DLL (S29) [C].

On *this* VAIO, KS is already installed: DEVSCAN (S33, logs/1) shows "Microsoft Streaming Clock Proxy"
(MSPCLOCK.sys, KSFILTER.INF), "Microsoft Streaming Service Proxy" (MSKSSRV.sys), MSTEE.sys, all dated 4-23-1999
(the 98 SE build date), plus the WebTV-for-Windows stream class minidrivers VBIdec.sys, ccdecode.sys, nabtsfec.sys
[C]. That STREAM.SYS itself is already in `C:\WINDOWS\SYSTEM32\DRIVERS` is likely (those VBI codecs are stream
class minidrivers) but **[U]**: check with `dir C:\WINDOWS\SYSTEM32\DRIVERS\STREAM.SYS`.

### 1.2 Win98 KS.INF `[KS.Registration]` (copy shipped in a Win98 camera package, S4) [C]

```
[Version]  signature="$CHICAGO$"  Class=MEDIA  LayoutFile=layout.inf, layout1.inf, layout2.inf
[KS.Registration]
AddReg=ProxyRegistration, CategoryRegistration, TopologyNodeRegistration, PlugInRegistration, PinNameRegistration, DeviceRegistration, AudFNameRegistration
CopyFiles=KSProxy.Files, KSDriver.Files
[DestinationDirs]  DefaultDestDir=11  KSProxy.Files=11  KSDriver.Files=10,system32\drivers
[ProxyRegistration]
HKCR,%Proxy.FilterId%,,,%Proxy.FilterDesc%                 ; CLSID\{17CCA71B-ECD7-11D0-B908-00A0C9223196} "Generic WDM Filter Proxy"
HKCR,%Proxy.FilterId%\InprocServer32,,,ksproxy.ax
[CategoryRegistration]
HKCR,%ActiveMovieCategories%\%GUID.Capture%,FriendlyName,,"WDM Streaming Capture Devices"   ; GUID.Capture = KSCATEGORY_CAPTURE
[DeviceRegistration]   ; RunOnce: rundll32 streamci,StreamingDeviceSetup  for MSPCLOCK and MSKSSRV (SW-enumerated)
[KSDriver.Files]  ks.sys
[KSProxy.Files]   ksuser.dll ksproxy.ax ksinterf.ax ksdata.ax ksvpintf.ax ksclockf.ax
```

Important Win98 difference: **Win98 KS.INF has no `[Stream.Registration]` and does not copy STREAM.SYS** [C] (S4).
The Windows 2000+ KS.INF has `[Stream.Registration] CopyFiles=StreamDriver.Files` (stream.sys) and Win2000 sample
INFs list `Needs=Stream.Registration,...` [C] (S31, S10 testcap.inf). Win98 camera INFs therefore copy
`stream.sys` themselves (OV511 INF: `usbovt.sys, omscan.sys, usbcamd.sys, stream.sys` in a `10,system32\drivers`
CopyFiles section with `LayoutFile=Layout.inf, Layout1.inf, Layout2.inf` so the files come from the Win98 CABs;
MR97310 INF also copies `stream.sys`) [C] (S5, S6).

### 1.3 Win98 KSCAPTUR.INF (Microsoft file, copies shipped in 1998/1999 camera packages, S3) [C]

```
[KSCAPTUR.Registration]
AddReg=VfWWDM,Categories,TopologyNodes,PlugIns,Filters
DelFiles=VfWWDM32.DelFile
CopyFiles=Filters.Files,VfWWDM.Files,VfWWDM32.Files
UpdateInis=VfWWDM.UpdateInis
[KSCAPTUR.Registration.NT]
AddReg=VfWWDM.NT,Categories,TopologyNodes,PlugIns,Filters,VfWWDM.AddReg.NT
[VfWWDM]
HKLM,SYSTEM\CurrentControlSet\Control\MediaResources\msvideo\MSVideo.VFWWDM,"Description",,"Microsoft WDM Image Capture"
HKLM,...\MSVideo.VFWWDM,"FriendlyName",,"Microsoft WDM Image Capture"
HKLM,...\MSVideo.VFWWDM,"Driver",,"vfwwdm.drv"
[VfWWDM.NT]  ... "Microsoft WDM Image Capture (Win32)" ... "Driver",,"vfwwdm32.dll"
[VfWWDM.AddReg.NT]  HKLM,Software\Microsoft\Windows NT\CurrentVersion\Drivers32,MSVideo,,VfWWDM32.dll
[VfWWDM.UpdateInis]
system.ini,drivers,,"MSVideo.VfWWDM=vfwwdm.drv"
[VfWWDM.Files]   ; "Memphis's 16bit VfWWDM video capture driver and interface with VfW appl." (windows\system)
vfwwdm.drv
[VfWWDM32.Files] ; "Memphis's 32bit helper DLL, serving vfwwdm.drv, it interfaces with WDM driver."
vfwwdm32.dll
[PlugIns]  kswdmcap.ax registered as: VideoInfoHeader/VideoInfoHeader2/AnalogVideo/VBI data-type handlers and the
           interface handlers IAMVideoProcAmp {C6E13360-...}, IAMCameraControl {C6E13370-...},
           IAMAnalogVideoDecoder, IAMVideoCompression, IAMDroppedFrames {C6E13344-...}, IAMVideoControl {6A2E0670-...}
           + property pages (VideoProcAmp, CameraControl, VideoDecoder, VideoStreamConfig)
[TopologyNodes] MediaCategories names for PINNAME_VIDEO_CAPTURE {FB6C4281-...} "Capture", PREVIEW {FB6C4282-...} "Preview", ...
```

So: the SYSTEM.INI `[drivers]` entry is **`MSVideo.VfWWDM=vfwwdm.drv`**, written by `Needs=KSCAPTUR.Registration`;
a camera INF does **not** write its own `msvideo=` line [C] (S3, and none of S5-S8 does; the W9967 INF has such
lines commented out, S7). The VfW device name programs see is "Microsoft WDM Image Capture" [C] (S3);
VirtualDub documents the Win2000/XP form "Microsoft WDM Image Capture (Win32)" [C] (S26).

### 1.4 What real Win98 USB camera INFs put in the install section [C]

OmniVision OV511 "VGA USB Camera Version98", DriverVer 1/18/1999, USBCAMD-based (S5), quoted in full where relevant:

```
[Version]  LayoutFile=Layout.inf, Layout1.inf, Layout2.inf  signature="$CHICAGO$"
           Class=Image  ClassGUID={6bdd1fc6-810f-11d0-bec7-08002be2092f}
[DestinationDirs]  Ovt.USBDCam.CopyDrivers=10,system32\drivers   Ovt.USBDCam.CopyCODEC=11
[Ovt]  %USB\VID_05A9&PID_0511.DeviceDesc%=Ovt.USBDCam,USB\VID_05A9&PID_0511
[Ovt.USBDCam]
Include=    ks.inf, kscaptur.inf, ksfilter.inf
Needs=      KS.Registration,KSCAPTUR.Registration,MSPCLOCK.Installation
AddReg=     Ovt.USBDCam.AddReg
UpdateInis= Ovt.USBDCam.UpdateIni
CopyFiles=  Ovt.USBDCam.CopyDrivers, Ovt.USBDCam.CopyCODEC
[Ovt.USBDCam.AddReg]
HKR,,DevLoader,,*ntkern
HKR,,NTMPDriver,,usbovt.sys
[Ovt.USBDCam.UpdateIni]
system.ini,drivers32,,"VIDC.I420=msh263.drv"
[Ovt.USBDCam.CopyDrivers]  usbovt.sys omscan.sys usbcamd.sys stream.sys
[Ovt.USBDCam.Interfaces]
AddInterface=%KSCATEGORY_CAPTURE%,GLOBAL,Ovt.USBDCam.Interface
[Ovt.USBDCam.Interface]   AddReg=Ovt.USBDCam.Intf.AddReg
[Ovt.USBDCam.Intf.AddReg]
HKR,,CLSID,,%ProxyVCap.CLSID%            ; {17CCA71B-ECD7-11D0-B908-00A0C9223196} = KsProxy
HKR,,FriendlyName,,%USB\VID_05A9&PID_0511.DeviceDesc%
HKR,,ExtensionDLL,,%Ovt.ExtensionDLL%    ; optional vendor VfW extension DLL
[Strings] KSCATEGORY_CAPTURE="{65E8773D-8F56-11D0-A3B9-00A0C9223196}"
```

Facts drawn from S5-S8 and S9:
- `NTMPDriver` names **only the minidriver** (`usbovt.sys`, `mr97310v.sys`, `usbvm326.sys`); STREAM.SYS (and USBCAMD.SYS)
  are not listed; they are loaded as PE import dependencies [C for the INF content; I for the loading mechanism].
  A comma list is legal when a device needs two drivers (`"USBW9967.SYS,W9967STI.SYS"`, S7; and on this VAIO
  `HDA.sys,sbemul.sys`, S33) [C]. No INF uses `OkToLoad` [C for S5-S8].
- Device interfaces are added from a **`[<install-section>.Interfaces]`** section with
  `AddInterface=<category GUID>,GLOBAL,<interface-install-section>` on Win98 too (OV511, MR97310 Win9x sections) [C].
  The reference string `GLOBAL` matches STREAM.SYS's internal create dispatch (`FilterDispatchGlobalCreate`
  in the 98 SE STREAM.SYS symbols, S14) [C for the symbol; I that this is why "GLOBAL" is required].
- The interface key gets `CLSID` = KsProxy and `FriendlyName`; nothing else is required [C] (S5, S6, S10).
  `FilterData` is not used by any Win98 camera INF found [C for S5-S8].
- Win98-era INFs register only `KSCATEGORY_CAPTURE`; Microsoft's samples register **both** `KSCATEGORY_CAPTURE`
  and `KSCATEGORY_VIDEO` {6994AD05-93EF-11D0-A3CC-00A0C9223196} (usbintel.inf, testcap.inf) [C] (S10, S11).
- Optional stream-class registry flags (`HKR,,PageOutWhenUnopened,3,01`, `PowerDownWhenUnopened`,
  `DontSuspendIfStreamsAreRunning` (Win9x only), `OkToHibernate` (Win98 only)) [C] (S9, S7, S10).
- Where Win98 stores interfaces: STREAM.SYS on 98 SE imports `IoRegisterDeviceInterface`,
  `IoSetDeviceInterfaceState`, `IoOpenDeviceInterfaceRegistryKey`, `IoGetDeviceInterfaces` from NTKERN (S14),
  so NTKERN implements device interfaces [C]. That they live under
  `HKLM\System\CurrentControlSet\Control\DeviceClasses\{category}\...\#GLOBAL` as on NT is **[U]**; after install,
  check with REGEDIT (search for `65E8773D`).

---

## 2. Stream class minidriver skeleton

### 2.1 DriverEntry and HW_INITIALIZATION_DATA

TESTCAP `DriverEntry` (S10, capmain.c), verbatim field set [C]:

```c
RtlZeroMemory(&HwInitData, sizeof(HwInitData));
HwInitData.HwInitializationDataSize = sizeof(HwInitData);      /* 60 bytes on x86 */
HwInitData.HwInterrupt              = NULL;
HwInitData.HwReceivePacket          = AdapterReceivePacket;     /* device SRBs */
HwInitData.HwCancelPacket           = AdapterCancelPacket;
HwInitData.HwRequestTimeoutHandler  = AdapterTimeoutPacket;
HwInitData.DeviceExtensionSize      = sizeof(HW_DEVICE_EXTENSION);
HwInitData.PerRequestExtensionSize  = sizeof(SRB_EXTENSION);
HwInitData.FilterInstanceExtensionSize = 0;
HwInitData.PerStreamExtensionSize   = sizeof(STREAMEX);
HwInitData.BusMasterDMA             = FALSE;
HwInitData.Dma24BitAddresses        = FALSE;
HwInitData.BufferAlignment          = 3;
HwInitData.DmaBufferSize            = 0;
HwInitData.TurnOffSynchronization   = TRUE;
return StreamClassRegisterAdapter(DriverObject, RegistryPath, &HwInitData);
```

- Layout: the Windows 2000 DDK struct ends `ULONG DmaBufferSize; ULONG Reserved[2];` = 60 bytes; XP renamed
  `Reserved[2]` to `NumNameExtensions/NameExtensionArray` and split the size field into
  `SizeOfThisPacket/StreamClassVersion` [C] (S12, mingw `ddk/strmini.h`). Use the W2K view: size = 60, leave the
  last 8 bytes zero. mingw sizes measured with i686-w64-mingw32-gcc 14: HW_INITIALIZATION_DATA 60,
  HW_STREAM_HEADER 40, HW_STREAM_INFORMATION 80, HW_STREAM_OBJECT 68, PORT_CONFIGURATION_INFORMATION 72,
  KS_DATARANGE_VIDEO 296, KS_VIDEOINFOHEADER 88, KS_FRAME_INFO 64, KSSTREAM_HEADER 48, KSALLOCATOR_FRAMING 24 [C, measured].
- `StreamClassRegisterMinidriver` is a `#define` alias of `StreamClassRegisterAdapter`; only the latter is
  exported [C] (S12, S23-adjacent doc `nf-strmini-streamclassregisteradapter`).
- `HwEventRoutine`/`NumNameExtensions`: not in the Win98 struct; leave zero [C] (S12).
- **TurnOffSynchronization**: Microsoft says class synchronization should *not* be used "when the minidriver is a
  bus-on-bus type driver (for example, a USB or 1394 peripheral driver) ... [that] calls requests down to the next
  layer at PASSIVE_LEVEL" [C] (S17). With it TRUE, "all requests are immediately and asynchronously called down to
  the minidriver in the context of the submitting thread at PASSIVE_LEVEL", except HwCancelPacket, the timeout
  handler and timer routines (DISPATCH_LEVEL) [C] (S16). With it FALSE, all entry points run at DISPATCH_LEVEL or
  raised IRQL [C] (S17), which forbids synchronous URB submission. **Use TRUE.** The 98 SE STREAM.SYS has both
  `SCBeginSynchronizedMinidriverCallin` and `SCBeginUnsynchronizedMinidriverCallin` (S14) [C].

### 2.2 Device SRBs (HwReceivePacket = StrMiniReceiveDevicePacket)

TESTCAP handles: SRB_INITIALIZE_DEVICE, SRB_UNINITIALIZE_DEVICE, SRB_OPEN_STREAM, SRB_CLOSE_STREAM,
SRB_GET_STREAM_INFO, SRB_GET_DATA_INTERSECTION, SRB_OPEN/CLOSE_DEVICE_INSTANCE, SRB_GET/SET_DEVICE_PROPERTY,
SRB_PAGING_OUT_DRIVER, SRB_CHANGE_POWER_STATE, SRB_INITIALIZATION_COMPLETE, SRB_UNKNOWN_DEVICE_COMMAND [C] (S10).
Every device SRB ends with `StreamClassDeviceNotification(DeviceRequestComplete, pSrb->HwDeviceExtension, pSrb)` [C] (S10).
With synchronization off, TESTCAP never sends `ReadyForNextDeviceRequest`/`ReadyForNextStream*Request` [C] (S10:
only `StreamRequestComplete`/`DeviceRequestComplete` appear).

1. **SRB_INITIALIZE_DEVICE** - `pSrb->CommandData.ConfigInfo` is PORT_CONFIGURATION_INFORMATION. The minidriver
   must set `ConfigInfo->StreamDescriptorSize = sizeof(HW_STREAM_HEADER) + N*sizeof(HW_STREAM_INFORMATION)` [C]
   (S21 srb-initialize-device; S10 HwInitialize). Lower device for URBs:
   - `ConfigInfo->PhysicalDeviceObject`: "the device object for the driver at the top of the driver stack when the
     class driver attaches ... Drivers use this member when calling IoCallDriver" [C] (S22); the W2K header comment
     says it is the result of `IoAttachDeviceToDeviceStack` [C] (S12). **Send URBs here.**
   - `ConfigInfo->RealPhysicalDeviceObject`: the real PDO, "must be used for registry access" [C] (S12, S22).
   - `ConfigInfo->ClassDeviceObject`: STREAM.SYS's FDO [C] (S22).
   Since STREAM.SYS owns the FDO, do USB configuration here (select config, find iso endpoint) or lazily at first
   SRB_OPEN_STREAM. These run at PASSIVE_LEVEL with TurnOffSynchronization=TRUE [C] (S16).
2. **SRB_GET_STREAM_INFO** - fill `pSrb->CommandData.StreamBuffer->StreamHeader` (HW_STREAM_HEADER) and
   `->StreamInfo[]` (HW_STREAM_INFORMATION) [C] (S21). Header fields: NumberOfStreams, SizeOfHwStreamInformation
   (=sizeof(HW_STREAM_INFORMATION)), NumDevPropArrayEntries/DevicePropertiesArray, NumDevEventArrayEntries/
   DeviceEventsArray, Topology (KSTOPOLOGY*), DeviceEventRoutine [C] (S12). TESTCAP's Topology lists
   `KSCATEGORY_VIDEO, KSCATEGORY_CAPTURE, ...` [C] (S10 capstrm.h). Per-stream (TESTCAP capture pin) [C] (S10):
   `NumberOfPossibleInstances=1, DataFlow=KSPIN_DATAFLOW_OUT, DataAccessible=TRUE, NumberOfFormatArrayEntries,
   StreamFormatsArray (PKSDATAFORMAT*), ClassReserved[4]=0, NumStreamPropArrayEntries, StreamPropertiesArray,
   NumStreamEventArrayEntries=0, StreamEventsArray=NULL, Category=&PINNAME_VIDEO_CAPTURE, Name=&PINNAME_VIDEO_CAPTURE,
   MediumsCount=1, Mediums=&StandardMedium {KSMEDIUMSETID_Standard,0,0}, BridgeStream=FALSE`.
3. **SRB_GET_DATA_INTERSECTION** - `pSrb->CommandData.IntersectInfo` (STREAM_DATA_INTERSECT_INFO: StreamNumber,
   DataRange, DataFormatBuffer, SizeOfDataFormatBuffer); the class feeds one KSDATARANGE at a time [C] (S21).
   TESTCAP `AdapterFormatFromRange`: match MajorFormat/SubFormat/Specifier + FormatSize, compare
   bFixedSizeSamples, bTemporalCompression, StreamDescriptionFlags, MemoryAllocationFlags and the whole
   KS_VIDEO_STREAM_CONFIG_CAPS; if `SizeOfDataFormatBuffer == sizeof(ULONG)` return only the size; else return
   KSDATAFORMAT + KS_VIDEOINFOHEADER copied from the *caller's* range, `FormatSize = sizeof(KSDATAFORMAT)+KS_SIZE_VIDEOHEADER(...)`,
   `ActualBytesTransferred = FormatSize`; too small -> STATUS_BUFFER_TOO_SMALL [C] (S10).
4. **SRB_OPEN_STREAM** - `pSrb->StreamObject->StreamNumber`, format in `pSrb->CommandData.OpenFormat`. Verify
   instance count and format, then set in the HW_STREAM_OBJECT: `ReceiveDataPacket`, `ReceiveControlPacket`,
   `Dma=FALSE`, `Pio=TRUE`, `StreamHeaderMediaSpecific=sizeof(KS_FRAME_INFO)`, `StreamHeaderWorkspace=0`,
   `HwClockObject={NULL,0}`, `Allocator=FALSE` [C] (S10 AdapterOpenStream + Streams[] table; S21 srb-open-stream).
5. **SRB_CLOSE_STREAM** - stop iso, cancel queued reads, drop instance count [C] (S10, S21).
6. **SRB_CHANGE_POWER_STATE** - `pSrb->DeviceState`; save/restore device state, return STATUS_SUCCESS or
   STATUS_NOT_IMPLEMENTED [C] (S21).
7. **SRB_PAGING_OUT_DRIVER** - only sent if INF sets `PageOutWhenUnopened`; disable interrupts/cancel callbacks,
   return STATUS_SUCCESS [C] (S21). Recommendation: do not set PageOutWhenUnopened (see 5).
8. **SRB_UNINITIALIZE_DEVICE** - free everything (also on surprise removal) [C] (S10).
Unknown commands: `pSrb->Status = STATUS_NOT_IMPLEMENTED` and complete [C] (S10).

### 2.3 Stream SRBs (ReceiveControlPacket / ReceiveDataPacket)

TESTCAP capture stream control packet handles SRB_PROPOSE_DATA_FORMAT, SRB_SET_DATA_FORMAT, SRB_GET_DATA_FORMAT,
SRB_SET_STREAM_STATE, SRB_GET_STREAM_STATE, SRB_GET_STREAM_PROPERTY, SRB_SET_STREAM_PROPERTY,
SRB_INDICATE_MASTER_CLOCK; completion is `StreamClassStreamNotification(StreamRequestComplete, pSrb->StreamObject, pSrb)` [C] (S10).

- **SRB_SET_STREAM_STATE**: `pSrb->CommandData.StreamState` in {KSSTATE_STOP, ACQUIRE, PAUSE, RUN} [C] (S21).
  Reset PictureNumber/DropCount on entry to ACQUIRE (or ACQUIRE->PAUSE), not on PAUSE<->RUN [C] (S19).
  On STOP complete all queued reads (DataUsed=0) [C] (S10).
- **SRB_READ_DATA**: only accept in PAUSE or RUN, else complete immediately; queue it; re-check for STOP race
  [C] (S21, S10). `pSrb->CommandData.DataBufferArray` -> KSSTREAM_HEADER array, `NumberOfBuffers` entries [C] (S21).
- **SRB_GET_STREAM_PROPERTY** `KSPROPERTY_CONNECTION_ALLOCATORFRAMING` (TESTCAP) [C] (S10):
  `RequirementsFlags = KSALLOCATOR_REQUIREMENTF_SYSTEM_MEMORY | KSALLOCATOR_REQUIREMENTF_INPLACE_MODIFIER |
  KSALLOCATOR_REQUIREMENTF_PREFERENCES_ONLY; PoolType = PagedPool; Frames = 2; FrameSize = biSizeImage;
  FileAlignment = 0; Reserved = 0; ActualBytesTransferred = sizeof(KSALLOCATOR_FRAMING)`.
- **SRB_GET_STREAM_PROPERTY** `KSPROPERTY_DROPPEDFRAMES_CURRENT` (PROPSETID_VIDCAP_DROPPEDFRAMES): fill
  PictureNumber, DropCount, AverageFrameSize; ActualBytesTransferred = sizeof(KSPROPERTY_DROPPEDFRAMES_CURRENT_S) [C] (S10).
- **SRB_INDICATE_MASTER_CLOCK**: store `pSrb->CommandData.MasterClockHandle` (may be NULL) [C] (S10).
- **HwRequestTimeoutHandler**: data SRBs may legitimately wait forever in PAUSE; TESTCAP just reloads
  `pSrb->TimeoutCounter = pSrb->TimeoutOriginal` [C] (S10).

### 2.4 How USBCAMD-based drivers did it [C unless marked]

USBCAMD (Win98 DDK, `usbcamd.sys`) is itself the stream class minidriver; the vendor driver calls
`USBCAMD_DriverEntry` and `USBCAMD_AdapterReceivePacket` and supplies callbacks [C] (S11; W2K usbcamd.lib exports
`USBCAMD_DriverEntry@20, USBCAMD_AdapterReceivePacket@16, USBCAMD_InitializeNewInterface@16,
USBCAMD_SelectAlternateInterface@8, USBCAMD_ControlVendorCommand@36, USBCAMD_GetRegistryKeyValue@20`, S13 sibling lib).
The original USBCAMD runs only on Win98; USBCAMD2 is for Win2000+ [C] (search summary of Microsoft's USBCAMD
"USBCAMD minidriver library" doc: https://msdn.microsoft.com/zh-cn/library/ff568621(v=vs.85)).
We cannot use USBCAMD (no UVC knowledge, needs a vendor callback DLL model) [I]; we copy its structure: iso URBs
to `ConfigInfo->PhysicalDeviceObject`, frame assembly in the URB completion routine (DISPATCH_LEVEL), completion of
the oldest queued SRB_READ_DATA when a frame is complete [I].

### 2.5 STREAM.SYS exports and calling conventions

Win2000 DDK `stream.lib` (S13), parsed import records (all `NAME_UNDECORATE` = the DLL export is the
**undecorated** name) [C]:

| Import symbol (what gcc must reference) | Export name | Conv. |
|---|---|---|
| `_StreamClassRegisterAdapter@12` | StreamClassRegisterAdapter | stdcall |
| `_StreamClassDeviceNotification` | StreamClassDeviceNotification | **cdecl, varargs** |
| `_StreamClassStreamNotification` | StreamClassStreamNotification | **cdecl, varargs** |
| `_StreamClassDebugPrint` | StreamClassDebugPrint | cdecl, varargs |
| `_StreamClassScheduleTimer@20` | StreamClassScheduleTimer | stdcall |
| `_StreamClassCallAtNewPriority@20` | StreamClassCallAtNewPriority | stdcall |
| `_StreamClassGetPhysicalAddress@20` | StreamClassGetPhysicalAddress | stdcall |
| `_StreamClassGetDmaBuffer@4` | StreamClassGetDmaBuffer | stdcall |
| `_StreamClassReenumerateStreams@8` | StreamClassReenumerateStreams | stdcall |
| `_StreamClassAbortOutstandingRequests@12` | StreamClassAbortOutstandingRequests | stdcall |
| `_StreamClassGetNextEvent@20` | StreamClassGetNextEvent | stdcall |
| `_StreamClassQueryMasterClock@16` | StreamClassQueryMasterClock | stdcall |
| `_StreamClassQueryMasterClockSync@8` | StreamClassQueryMasterClockSync | stdcall |
| `_StreamClassCompleteRequestAndMarkQueueReady@4` | ...CompleteRequestAndMarkQueueReady | stdcall |
| `_StreamClassReadWriteConfig@20` | StreamClassReadWriteConfig | stdcall |
| `_StreamClassRegisterFilterWithNoKSPins@24` | ...RegisterFilterWithNoKSPins | stdcall |
| `_StreamClassDebugAssert@16`, `_StreamClassLogError@16`, `_StreamClassPnPAddDeviceWorker@12`, `_DllUnload@0` | (same, undecorated) | stdcall |

The 98 SE STREAM.SYS symbol table (S14) contains every one of these functions with the same decorations
(`_StreamClassRegisterAdapter@12` in segment PAGE, `_StreamClassStreamNotification`/`_StreamClassDeviceNotification`
without `@n`, `_StreamClassScheduleTimer@20`, ...) [C]. Whether the 98 SE **export table** uses undecorated names
like Win2000 is **[U]**: USBD.SYS is the warning case (the Win2000 usbd.lib keeps both an undecorated name and a
literal `_USBD_CreateConfigurationRequestEx@8`-style decorated export for the `Ex` functions, which is why our
`usbd98.def` imports decorated names) [C] (S13 sibling usbd.lib). Before building, copy
`C:\WINDOWS\SYSTEM32\DRIVERS\STREAM.SYS` to the Mac and run `i686-w64-mingw32-objdump -p STREAM.SYS`.

**mingw header trap [C]**: mingw-w64's `ddk/strmini.h` declares `StreamClassAbortOutstandingRequests`,
`StreamClassGetNextEvent`, `StreamClassQueryMasterClock` and `StreamClassRegisterFilterWithNoKSPins` *without*
`STREAMAPI`, so gcc treats them as cdecl; the real ones are stdcall (DDK builds default to `/Gz`; stream.lib shows
`@12/@20/@16/@24`) (S12, S13). Redeclare any of these you use with `__stdcall`. The callback typedefs
(`PHW_RECEIVE_DEVICE_SRB` etc.) correctly use `STREAMAPI`=`__stdcall` [C] (mingw strmini.h). mingw ships no
`libstream.a`; build one with dlltool from a `.def` (`StreamClassRegisterAdapter@12` + `--kill-at` gives import name
`StreamClassRegisterAdapter`; the two notification functions are plain names).

---

## 3. Video formats and what VFWWDM needs

### 3.1 Structures and GUIDs [C] (mingw ksmedia.h/ks.h; S10; S18)

```
KS_DATARANGE_VIDEO (296 B) = { KSDATARANGE DataRange (64 B: FormatSize, Flags, SampleSize, Reserved,
                                 MajorFormat, SubFormat, Specifier);
                               BOOL bFixedSizeSamples; BOOL bTemporalCompression;
                               DWORD StreamDescriptionFlags; DWORD MemoryAllocationFlags;
                               KS_VIDEO_STREAM_CONFIG_CAPS ConfigCaps (128 B, at +80);
                               KS_VIDEOINFOHEADER VideoInfoHeader (88 B, at +208) }
KS_VIDEO_STREAM_CONFIG_CAPS = { GUID guid; ULONG VideoStandard; SIZE InputSize, MinCroppingSize, MaxCroppingSize;
  int CropGranularityX/Y, CropAlignX/Y; SIZE MinOutputSize, MaxOutputSize; int OutputGranularityX/Y,
  StretchTapsX/Y, ShrinkTapsX/Y; LONGLONG MinFrameInterval (at +104), MaxFrameInterval; LONG Min/MaxBitsPerSecond }
KS_VIDEOINFOHEADER = { RECT rcSource, rcTarget; DWORD dwBitRate, dwBitErrorRate; REFERENCE_TIME AvgTimePerFrame;
                       KS_BITMAPINFOHEADER bmiHeader }
KS_FRAME_INFO = { ULONG ExtendedHeaderSize; DWORD dwFrameFlags; LONGLONG PictureNumber; LONGLONG DropCount;
                  HANDLE hDirectDraw; HANDLE hSurfaceHandle; RECT DirectDrawRect; DWORD Reserved1..4 }  (64 B)
```

| Name | GUID |
|---|---|
| KSDATAFORMAT_TYPE_VIDEO | 73646976-0000-0010-8000-00aa00389b71 |
| KSDATAFORMAT_SPECIFIER_VIDEOINFO | 05589f80-c356-11ce-bf01-00aa0055595a |
| MEDIASUBTYPE_RGB24 | e436eb7d-524f-11ce-9f53-0020af0ba770 |
| YUY2 / I420 / IYUV subtypes | FOURCC-0000-0010-8000-00aa00389b71 (FOURCC as Data1, e.g. 0x32595559 'YUY2', 0x56555949 'IYUV') |
| PINNAME_VIDEO_CAPTURE / _PREVIEW | fb6c4281- / fb6c4282-0353-11d1-905f-0000c0cc16ba |
| KSCATEGORY_CAPTURE / KSCATEGORY_VIDEO | 65E8773D-8F56-11D0-A3B9-00A0C9223196 / 6994AD05-93EF-11D0-A3CC-00A0C9223196 |
| KSPROPSETID_Connection | 1D58C920-AC9B-11CF-A5D6-28DB04C10000 |
| PROPSETID_VIDCAP_DROPPEDFRAMES / VIDEOPROCAMP / VIDEOCONTROL | C6E13344-... / C6E13360-... / 6a2e0670-28e4-11d0-a18c-00a0c9118956 |

TESTCAP's RGB24 range shows how each field is filled (FormatSize=sizeof(KS_DATARANGE_VIDEO), SampleSize=w*h*3,
bFixedSizeSamples=TRUE, bTemporalCompression=TRUE, ConfigCaps.guid=SPECIFIER_VIDEOINFO, MinFrameInterval=333667,
MaxFrameInterval=640000000, bmiHeader {biSize=40, biWidth, biHeight=+h, biPlanes=1, biBitCount=24,
biCompression=KS_BI_RGB, biSizeImage=w*h*3}) [C] (S10). The Intel USB camera (inbox Win98 driver) uses one
KS_DATARANGE_VIDEO **per discrete size** with Min=Max for cropping/output sizes, subtype IYUV, 12 bpp,
`StreamDescriptionFlags = KS_VIDEOSTREAM_CAPTURE` [C] (S11 intelcam.c). Each colour space needs its own range [C] (S10).

### 3.2 Required properties per Microsoft [C] (S18)

Capture/preview pins: data range KS_DATARANGE_VIDEO, specifier VIDEOINFO, extended header KS_FRAME_INFO,
**required property sets KSPROPSETID_Connection and PROPSETID_VIDCAP_DROPPEDFRAMES**, no required events.
KSPROPSETID_Pin / Topology / Stream / Clock are implemented by STREAM.SYS itself (98 SE STREAM.SYS has
`SCFilterPinPropertyHandler`, `SCFilterPinIntersectionHandler`, `SCFilterTopologyHandler`, `KSPROPSETID_Pin`,
`KSPROPSETID_Connection`, `ClockDispatchCreate`, ...) [C] (S14).

### 3.3 What VFWWDM32 actually does on Win98 / 98 SE [C from symbol names in S15 unless marked]

From the 98 and 98 SE debug-symbol listings of VFWWDM32.DLL (S15):
- Device list: `CLSID_SystemDeviceEnum` + `CLSID_VideoInputDeviceCategory` (DirectShow System Device Enumerator),
  in **both** Win98 and 98 SE; no SetupDi imports. So the camera must appear in DirectShow's "Video Capture
  Sources" category via KsProxy [C]. The user picks the device in VfWWDM's Video Source dialog
  (`CExtInGeneral::FillVideoDevicesList`); the choice is stored as `TargetDeviceFriendlyName` /
  `TargetDeviceOpenExclusively` / device path in the registry (`CClassDriver::WriteDevicePath`) [C; key path U].
  Modern descriptions agree: one-filter graph, device chosen via capDlgVideoSource, one camera per process [C] (S25).
- Streaming: gets the kernel handle via `IID_IKsObject`, opens the **capture pin** (`GetCapturePinID`) with
  `ksuser!KsCreatePin`, sets state (`CImageClass::SetState(KSSTATE)`), reads frames with DeviceIoControl in
  `CStreamingThread::SyncReadDataLoop` [C].
- It reads **KSPROPERTY_CONNECTION_ALLOCATORFRAMING** (`GetAllocatorFraming`, debug strings
  "m_AllocatorFraming->Frames = %d", "m_AllocatorFraming.FrameSize == ...") [C]; FrameSize must equal biSizeImage [I].
- It builds its format list from the pin's data ranges (`CreateDriverSupportedDataRanges`, `VfWWDMDataIntersection`,
  "CreatePin: DataRange biCompression...") [C]; the Format dialog names RGB formats ("RGB 24", "RGB 565 (16 bit)",
  "RGB 555 (16 bit)", "RGB 8", "RGB 32", "RGB Monochrome") and shows other formats by FOURCC
  ("#PIN# Request image format: FourCC...") [C].
- Preview pin is used only for **overlay** (DirectShow preview graph with OVMixer: "Failed to render the preview
  pin", "This device use OVMixer()") [C]; a capture-only driver is fine for capCreateCaptureWindow
  preview-by-frames [I, supported by: the inbox Intel USB camera exposes only Capture and Still pins, S11].
  Microsoft also says single-stream cameras must *not* fake a preview pin (Smart Tee exists) [C] (S18).
- Source dialog pages: `CExtInCameraControls` and property pages via `OleCreatePropertyFrame`; GUIDs referenced
  include PROPSETID_VIDCAP_VIDEOPROCAMP and _CAMERACONTROL [C]. Supporting VideoProcAmp/CameraControl is optional;
  pages simply do not appear otherwise [I]. VideoControl and DroppedFrames are not referenced by VfWWDM32 symbols
  [C for absence in S15]; implement DroppedFrames anyway because S18 calls it required (DirectShow/AMCAP) [C].
- It needs the matching 16-bit driver ("Do not have a matching vfwwdm.dr[v]") [C].

Win98 vs Win2000 [C] (S3): Win98 path is VfW app -> MSVIDEO/AVICAP -> **vfwwdm.drv (16-bit)** -> vfwwdm32.dll ->
KsProxy/ksuser -> STREAM.SYS; on NT the 32-bit `vfwwdm32.dll` is itself the VfW driver (`Drivers32 MSVideo=VfWWDM32.dll`).
Win98 needs at least 98 SE for some stream class drivers in practice (btwincap: "You NEED at least Win98 Second
edition") [C] (S28).

### 3.4 Data buffer / KS_FRAME_INFO / timestamps

Per frame (TESTCAP, S10, and S19) [C]:
```c
PKSSTREAM_HEADER h = pSrb->CommandData.DataBufferArray;
PKS_FRAME_INFO fi = (PKS_FRAME_INFO)(h + 1);   /* extended header right after KSSTREAM_HEADER */
/* copy image into h->Data, h->DataUsed = biSizeImage */
StrmEx->FrameInfo.ExtendedHeaderSize = fi->ExtendedHeaderSize;  /* keep caller's size */
*fi = StrmEx->FrameInfo;                        /* PictureNumber++, DropCount, dwFrameFlags=0 */
h->OptionsFlags = 0;  if (discontinuity) h->OptionsFlags |= KSSTREAM_HEADER_OPTIONSF_DATADISCONTINUITY;
h->PresentationTime.Numerator = h->PresentationTime.Denominator = 1;  h->Duration = AvgTimePerFrame;
if (hMasterClock) { h->PresentationTime.Time = streamTime;
                    h->OptionsFlags |= KSSTREAM_HEADER_OPTIONSF_TIMEVALID | KSSTREAM_HEADER_OPTIONSF_DURATIONVALID; }
else              { h->PresentationTime.Time = 0;  /* clear TIMEVALID/DURATIONVALID */ }
h->OptionsFlags |= KSSTREAM_HEADER_OPTIONSF_SPLICEPOINT;
StreamClassStreamNotification(StreamRequestComplete, pSrb->StreamObject, pSrb);
```
- **No master clock is fine**: TESTCAP "If there isn't a clock available, then capture immediately"; "Testcap,
  like most video capture drivers, does not act as clock source" [C] (S10). USB conferencing cameras "should time
  stamp their data packets with a clock provided by another component" [C] (S20). So: do not expose a clock
  (`HwClockObject = {NULL,0}`), timestamp only when SRB_INDICATE_MASTER_CLOCK gave a handle
  (`StreamClassQueryMasterClockSync`), otherwise send untimed frames [C pattern; I that VfWWDM passes no clock].
- Write at most `fi->ExtendedHeaderSize` bytes of KS_FRAME_INFO in case a client allocates a smaller header [I].
- Frame rate: drivers must match the requested AvgTimePerFrame or pick the next lower rate [C] (S10 readme).

---

## 4. NetMeeting 3.01

- NetMeeting needs a **VfW capture driver** (its download page lists a "Video for Windows capture driver" as the
  video requirement: https://legacyupdate.net/download-center/download/23745/microsoft-netmeeting) [C].
  The btwincap FAQ says NetMeeting has no dialog to select the *video input* of a WDM capture device, so it must be
  set in another program first (S28 Q01) [C]. By the same logic, with VfWWDM the camera NetMeeting gets is the one
  last selected in VfWWDM's Video Source dialog (from AMCAP/VidCap/our viewer), stored as
  `TargetDeviceFriendlyName` [I from S15]. With only one WDM camera installed this does not matter [I].
- Names: VfW enumeration (capGetDriverDescription) shows the mapper, "Microsoft WDM Image Capture" [C] (S3);
  the camera's own name appears inside VfWWDM's Source dialog and in DirectShow, and comes from the interface
  `FriendlyName` (KsProxy filter "friendly name ... will depend on the underlying driver") [C] (S27), not from the
  Image-class DeviceDesc [I]. Whether NetMeeting 3.01 lists the camera's FriendlyName instead of the mapper name is **[U]**.
- Sizes: H.323 terminals with video must support H.261 QCIF (176x144) [C] (S30 Wikipedia H.323); NetMeeting's
  Small/Medium/Large send sizes correspond to SQCIF 128x96 / QCIF 176x144 / CIF 352x288 [I, not found in a
  primary source]. Our camera's native 176x144 covers the default. 128x96 (centre crop of 160x120) and 352x288
  (centre crop of 640x480 or scaled) can be synthesised cheaply if NetMeeting greys out sizes [I].
- Formats: no primary source found for NetMeeting 3.01's accepted capture formats **[U]**. Evidence:
  the inbox Win98 Intel USB camera delivers **only IYUV** (176x144, 160x120, 320x240) and was a NetMeeting
  camera [C for format list, S11]; the OV511 Win98 INF registers `VIDC.I420=msh263.drv` so NetMeeting's H.263
  codec handles I420 [C] (S5); a 1999-era QuickCam sheet lists RGB 16/24/32, YUY2, YVU9, I420 for NetMeeting-era
  drivers [C] (S30 farnell). YUY2 display in VfW needs a VIDC.YUY2 decompressor; MSYUV.DLL (YUY2/UYVY/YVYU -> RGB)
  is on the Win98 CD [C] (S2, S32) but whether 98 SE registers it as `VIDC.YUY2` in SYSTEM.INI is **[U]**; the
  W9967 camera INF installs its own `vidc.YUY2` codec, suggesting it was not reliable [C for the INF, S7; I for the reason].
- Recommendation [I]: offer **RGB24 bottom-up first** (no codec needed for display or for the H.263 encoder's RGB
  input path), then **I420/IYUV** (NetMeeting-native, half the bytes of RGB24, cheap from YUY2), and optionally
  YUY2 last. RGB24 rows at 640/320/176/160 px are already DWORD-aligned (1920/960/528/480 bytes).

---

## 5. Known pitfalls

1. **Export names / calling conventions** - see 2.5: varargs notifications are cdecl; four mingw prototypes are
   wrong; verify the Win98 STREAM.SYS export spelling before trusting a `.def` [C/U].
2. **NTKERN import limits** - a safe whitelist is what 98 SE STREAM.SYS itself imports from NTOSKRNL/HAL (S14):
   e.g. `IoAttachDeviceToDeviceStack, IoBuildDeviceIoControlRequest, IoAllocateIrp, IoFreeIrp, IofCallDriver,
   IofCompleteRequest, IoAllocateMdl, IoFreeMdl, MmBuildMdlForNonPagedPool, MmMapLockedPages, KeInitializeEvent,
   KeWaitForSingleObject, KeSetEvent, KeInitializeTimer, KeSetTimer, KeCancelTimer, KeInitializeDpc,
   KeInsertQueueDpc, KeInitializeSpinLock, KfAcquireSpinLock/KfReleaseSpinLock (fastcall, HAL),
   KefAcquireSpinLockAtDpcLevel, ExAllocatePoolWithTag, ExFreePool, ExQueueWorkItem, PoRequestPowerIrp,
   PoStartNextPowerIrp, IoOpenDeviceRegistryKey, IoGetDeviceProperty, ZwQueryValueKey, KeQueryPerformanceCounter,
   InterlockedIncrement/Decrement/Exchange (fastcall)` [C]. Anything else: check NTKERN exports first.
3. **IRQL** - with TurnOffSynchronization=TRUE, device/stream SRBs arrive at PASSIVE_LEVEL; cancel, timeout and
   timer callbacks at DISPATCH_LEVEL; URB completion routines at DISPATCH_LEVEL [C] (S16). Our own queues need
   spin locks; multiple requests can arrive concurrently [C] (S16). Project note: Win98 `KeGetCurrentIrql` is
   unreliable, so do not assert on it (project memory, Wi-Fi port).
4. **SRB serialization** - none from the class when sync is off: the driver queues SRB_READ_DATA itself, handles
   HwCancelPacket for any queued SRB (search all streams), and handles the read/STOP race [C] (S10, S16).
5. **Paging** - STREAM.SYS can page the whole minidriver (`MmPageEntireDriver` is in its imports, S14) when
   `PageOutWhenUnopened=1` [C] (S9, S21). Leave it off; never put code reached from completion/cancel/timer paths
   in a pageable section [I].
6. **Isochronous USB from a stream minidriver** - SRBs arrive in user threads; keep N iso URBs permanently in
   flight from the first RUN (or PAUSE) and complete reads from the completion routine; never block in
   ReceiveDataPacket [I, USBCAMD model]. On this VAIO the camera sits behind the community `usbehci.sys`
   (USB 2.0) driver; high-speed iso support there must be proven with CAMTEST first [U].
7. **Timeouts** - stream class times out queued SRBs; reload `TimeoutCounter` in HwRequestTimeoutHandler [C] (S10).
8. **KS 1.0 on Win98** - Win98 has only the stream class model (STREAM.SYS) for capture minidrivers; Microsoft now
   calls it obsolete and kept "for backward compatibility" (S24). AVStream (the KS 1.1 minidriver API in KS.SYS)
   came later and is not usable on Win98 [I]. The 98 SE STREAM.SYS imports its KS helpers
   (`KsDispatchInvalidDeviceRequest`, `KsDispatchFastIoDeviceControlFailure`, ...) from KS.SYS (S14) [C].
9. **Reachability** - VfW apps reach the driver only through VfWWDM -> DirectShow device enumerator -> KsProxy;
   so KS.Registration + KSCAPTUR.Registration (KsProxy, kswdmcap.ax, VfWWDM) and the interface `CLSID`/`FriendlyName`
   are mandatory; without the CLSID value KsProxy is not used [C] (S3, S4, S5, S15).
10. **One camera per process; exclusive open** - VfWWDM limits a process to one camera; our `NumberOfPossibleInstances=1`
    means a second app gets an error while the first streams [C] (S25, S10).
11. **Structure alignment** - KS_VIDEO_STREAM_CONFIG_CAPS contains LONGLONGs; with mingw the offsets match MSVC
    (MinFrameInterval at +104, ConfigCaps at +80, VideoInfoHeader at +208 in KS_DATARANGE_VIDEO); add
    `_Static_assert`s for these numbers [C, measured].
12. **Win98 DeviceClasses / interface registry layout** is unverified [U]; inspect after first install.

---

## 6. Open questions to settle on the VAIO

1. Export names of `C:\WINDOWS\SYSTEM32\DRIVERS\STREAM.SYS` (undecorated as on Win2000?) and its file version.
2. Is STREAM.SYS already present? (`dir`), is `MSVideo.VfWWDM=vfwwdm.drv` already in SYSTEM.INI `[drivers]`?
3. Does `SYSTEM.INI [drivers32]` contain `VIDC.YUY2=`, `VIDC.I420=`, `VIDC.IYUV=`? (decides which formats preview without codecs).
4. Does the camera appear in AMCAP / GraphEdit "Video Capture Sources" with only KSCATEGORY_CAPTURE, or only with
   KSCATEGORY_VIDEO added?
5. What NetMeeting 3.01 lists under Tools > Options > Video capture device.

---

## 7. Sources

- S1 Windows 98 Resource Kit, Ch. 12 Multimedia: https://learn.microsoft.com/en-us/previous-versions//cc768182(v=technet.10)
- S2 Windows 98 CAB contents listing: http://tinas-sliderules.me.uk/WinCabs.HTM
- S3 KSCAPTUR.INF (Win98, "Modified by Jetcam 09-Dec-1998"): https://contents.driverguide.com/content.php?id=835367&path=drv%2FKSCAPTUR.INF ; unmodified Win98 copy: https://contents.driverguide.com/content.php?id=110001&path=DSC-350+1.3.2%2F98%2FKSCAPTUR.INF
- S4 KS.INF (Win98 copy): https://contents.driverguide.com/content.php?id=110001&path=DSC-350+1.3.2%2F98%2FKS.INF
- S5 OmniVision OV511 OVTCAM.INF (Win98, 1999): https://contents.driverguide.com/content.php?id=367139&path=ovtcam.inf
- S6 MARS MR97310 INF (98/ME/2000): https://contents.driverguide.com/content.php?id=1140696&path=oem36.inf
- S7 Winbond W9967 USBW9967.INF: https://contents.driverguide.com/content.php?id=1625624&path=Driver%2FWinME%2FUSBW9967.INF
- S8 A4Tech usbvm326.inf (Win98 folder): https://contents.driverguide.com/content.php?id=1305941&path=Win98%2Fdata1.cab%2Fdriver_files%2Fusbvm326.inf
- S9 Stream Class Registry Values: https://learn.microsoft.com/en-us/windows-hardware/drivers/stream/stream-class-registry-values
- S10 TESTCAP sample (DDK 3790.1830): https://github.com/0x25bit/Labs/tree/master/Labs/WinDDK/3790.1830/src/wdm/videocap/testcap (capmain.c, capvideo.c, capstrm.h, testcap.inf, testcap.htm)
- S11 USBINTEL sample (WDK 7600): https://github.com/0x25bit/Labs/tree/master/Labs/WinDDK/7600.16385.1/src/videocap/usbintel/sys (intelcam.c, usbintel.inf, prpobj.h)
- S12 Windows 2000 DDK strmini.h: https://github.com/0x25bit/Labs/blob/master/Labs/WinDDK/3790.1830/inc/ddk/wdm/w2k/strmini.h
- S13 Windows 2000 DDK stream.lib (also usbd.lib, usbcamd.lib alongside): https://github.com/0x25bit/Labs/tree/master/Labs/WinDDK/3790.1830/lib/w2k/i386
- S14 Windows 98 SE STREAM.SYS symbol/segment/import listing: https://github.com/Midageproject/midageproject.github.io/blob/gh-pages/explorer/Windows%2098SE%20Retail/stream.sys/index.html
- S15 VFWWDM32.DLL symbols for Win98 / 98 SE retail+debug: https://github.com/Midageproject/midageproject/blob/master/db/components/vfwwdm32.dll.yaml
- S16 Minidriver Synchronization: https://learn.microsoft.com/en-us/windows-hardware/drivers/stream/minidriver-synchronization
- S17 Synchronization Examples: https://learn.microsoft.com/en-us/windows-hardware/drivers/stream/synchronization-examples
- S18 Capture, Preview, and Still Category: https://learn.microsoft.com/en-us/windows-hardware/drivers/stream/capture--preview--and-still-category
- S19 Capturing Video: https://learn.microsoft.com/en-us/windows-hardware/drivers/stream/capturing-video
- S20 Time Stamps: https://learn.microsoft.com/en-us/windows-hardware/drivers/stream/time-stamps
- S21 SRB reference: https://learn.microsoft.com/en-us/windows-hardware/drivers/stream/srb-initialize-device , .../srb-get-stream-info , .../srb-open-stream , .../srb-get-data-intersection , .../srb-read-data , .../srb-set-stream-state , .../srb-change-power-state , .../srb-paging-out-driver
- S22 PORT_CONFIGURATION_INFORMATION: https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/strmini/ns-strmini-_port_configuration_information
- S23 HW_INITIALIZATION_DATA: https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/strmini/ns-strmini-_hw_initialization_data
- S24 Video Capture Devices (VfW-to-WDM mapper "as part of the operating system"): https://learn.microsoft.com/en-us/windows-hardware/drivers/stream/video-capture-devices
- S25 alax.info, "Video for Windows API and Multiple Cameras": https://alax.info/blog/1633
- S26 VirtualDub capture docs: https://www.virtualdub.org/docs_capture.html
- S27 DirectShow WDM Video Capture Filter / Filter Categories: https://learn.microsoft.com/en-us/windows/win32/directshow/wdm-video-capture-filter , https://learn.microsoft.com/en-us/windows/win32/directshow/filter-categories
- S28 btwincap (open-source Win98SE+ stream class capture driver) FAQ: https://btwincap.sourceforge.net/faq.html
- S29 KB Q181661 (Win95 OSR2.1 USB supplement files): https://github.com/jeffpar/kbarchive/blob/master/txt/181/Q181661.TXT
- S30 H.323: https://en.wikipedia.org/wiki/H.323 ; QuickCam technical sheet: https://www.farnell.com/datasheets/96918.pdf
- S31 ReactOS ks.inf (shows NT-style [Stream.Registration]): https://github.com/reactos/reactos/blob/master/media/inf/ks.inf
- S32 MSYUV codec: https://learn.microsoft.com/en-us/windows/win32/directshow/msyuv-color-space-converter-codec
- S33 This machine's DEVSCAN report: `system/devscan/logs/1/DEVSCAN.TXT` (local)

---

## 8. Implementation checklist

In order. Items marked [U] depend on the on-target checks in section 6.

**A. Verify on the VAIO (before writing code)**
1. Dump STREAM.SYS exports/version; confirm undecorated names [U]. Confirm STREAM.SYS, KS.SYS, KSUSER.DLL,
   KSPROXY.AX, KSWDMCAP.AX, VFWWDM.DRV, VFWWDM32.DLL exist; note SYSTEM.INI `MSVideo.VfWWDM=` and `VIDC.*` lines.
2. Prove iso streaming works with the existing W98CAM.SYS + CAMTEST.EXE (all four sizes).

**B. Build plumbing**
3. `driver/stream98.def` -> `libstream98.a` (dlltool `--kill-at`): stdcall `StreamClassRegisterAdapter@12`,
   `StreamClassScheduleTimer@20`, `StreamClassCallAtNewPriority@20`, `StreamClassQueryMasterClockSync@8`,
   `StreamClassReenumerateStreams@8` (only what is used); cdecl `StreamClassDeviceNotification`,
   `StreamClassStreamNotification`. Link order: stream98, usbd98, ntoskrnl, hal.
4. Own header shim: include mingw `ddk/strmini.h` (define `TCHAR` first; mingw ksmedia.h needs it), redeclare
   any of the four non-STREAMAPI functions as `__stdcall` if used; `_Static_assert` sizes from 2.1/5.11.

**C. Driver (W98CAM.SYS becomes a stream class minidriver)**
5. `DriverEntry`: zeroed HW_INITIALIZATION_DATA (size 60), HwReceivePacket/HwCancelPacket/HwRequestTimeoutHandler,
   DeviceExtensionSize, PerStreamExtensionSize, PerRequestExtensionSize, FilterInstanceExtensionSize=0,
   BusMasterDMA=FALSE, Dma24BitAddresses=FALSE, BufferAlignment=3, DmaBufferSize=0, **TurnOffSynchronization=TRUE**,
   return `StreamClassRegisterAdapter(DriverObject, RegistryPath, &init)`. Remove our own AddDevice/IRP dispatch
   (STREAM.SYS installs them).
6. SRB_INITIALIZE_DEVICE: save `ConfigInfo->PhysicalDeviceObject` (URB target) and `RealPhysicalDeviceObject`;
   read device+config descriptors, parse UVC (reuse uvc/uvc.c), find VS interface, iso endpoint, alt settings;
   set `StreamDescriptorSize = sizeof(HW_STREAM_HEADER) + 1*sizeof(HW_STREAM_INFORMATION)`.
7. SRB_GET_STREAM_INFO: one stream: OUT, DataAccessible, Category=Name=PINNAME_VIDEO_CAPTURE, StandardMedium,
   format array (see 9), stream property sets = {KSPROPSETID_Connection: ALLOCATORFRAMING (get);
   PROPSETID_VIDCAP_DROPPEDFRAMES: DROPPEDFRAMES_CURRENT (get)}; header Topology categories
   {KSCATEGORY_VIDEO, KSCATEGORY_CAPTURE}; no device property sets in v1.
8. SRB_GET_DATA_INTERSECTION: TESTCAP `AdapterFormatFromRange` logic (size-only query, BUFFER_TOO_SMALL,
   copy caller's VIDEOINFOHEADER).
9. Formats, one KS_DATARANGE_VIDEO each, discrete sizes (Min=Max), AvgTimePerFrame 333333 (30 fps),
   MinFrameInterval 333333, MaxFrameInterval e.g. 10000000:
   RGB24 (bottom-up, biHeight>0) 176x144, 160x120, 320x240, 640x480; then I420 or IYUV same sizes;
   optional YUY2 same sizes; optional synthesised 128x96 and 352x288 RGB24/I420 [I].
10. SRB_OPEN_STREAM: validate format (subtype, width, height, biSizeImage), set stream object
    (ReceiveDataPacket, ReceiveControlPacket, Pio=TRUE, Dma=FALSE, StreamHeaderMediaSpecific=sizeof(KS_FRAME_INFO),
    HwClockObject zero, Allocator=FALSE), pick UVC frame index for the size; NumberOfPossibleInstances=1.
11. Stream control: SET/GET_STREAM_STATE (STOP: stop iso, cancel queued reads; ACQUIRE/PAUSE: UVC probe/commit,
    select alt setting, start iso URBs, reset PictureNumber/DropCount; RUN: deliver), GET_STREAM_PROPERTY
    (allocator framing Frames=2..4, FrameSize=biSizeImage; dropped frames), INDICATE_MASTER_CLOCK (store handle),
    PROPOSE/SET_DATA_FORMAT (accept only formats we list), others STATUS_NOT_IMPLEMENTED.
12. SRB_READ_DATA: reject when STOP; queue under spin lock; iso completion routine assembles UVC payloads, on
    end-of-frame converts YUY2 -> RGB24 bottom-up / I420 (integer tables, no FPU) into the oldest queued SRB,
    fills KS_FRAME_INFO (bounded by ExtendedHeaderSize), DataUsed, OptionsFlags (SPLICEPOINT, DISCONTINUITY after
    drops, TIMEVALID only with a master clock), completes with `StreamRequestComplete`; no queued SRB -> DropCount++.
13. HwCancelPacket (DISPATCH): remove from our queue, DataUsed=0, STATUS_CANCELLED, complete. Timeout handler:
    reload TimeoutCounter for queued reads.
14. SRB_CLOSE_STREAM / SRB_UNINITIALIZE_DEVICE / SRB_CHANGE_POWER_STATE (D0 ok; D3: stop iso) /
    SRB_PAGING_OUT_DRIVER (STATUS_SUCCESS) / unknown -> NOT_IMPLEMENTED; every device SRB completed with
    `StreamClassDeviceNotification(DeviceRequestComplete, ...)`.
15. Keep all code non-paged; import only from the 5.2 whitelist + USBD (usbd98.def).

**D. INF (W98CAM.INF)**
16. `[Version]` Signature="$CHICAGO$", Class=Image, ClassGUID={6bdd1fc6-810f-11d0-bec7-08002be2092f},
    `LayoutFile=layout.inf, layout1.inf, layout2.inf` (lets STREAM.SYS come from the Win98 CABs).
17. Install section:
    ```
    [W98CAM]
    Include=ks.inf, kscaptur.inf
    Needs=KS.Registration, KSCAPTUR.Registration
    AddReg=W98CAM.AddReg
    CopyFiles=W98CAM.Files, W98CAM.Stream
    [W98CAM.AddReg]
    HKR,,DevLoader,,*ntkern
    HKR,,NTMPDriver,,W98CAM.SYS
    [W98CAM.Files]   W98CAM.SYS
    [W98CAM.Stream]  stream.sys            ; only if section 6 shows it missing; else omit
    [DestinationDirs] W98CAM.Files=10,System32\Drivers  W98CAM.Stream=10,System32\Drivers
    [W98CAM.Interfaces]
    AddInterface={65E8773D-8F56-11D0-A3B9-00A0C9223196},GLOBAL,W98CAM.Intf   ; KSCATEGORY_CAPTURE
    AddInterface={6994AD05-93EF-11D0-A3CC-00A0C9223196},GLOBAL,W98CAM.Intf   ; KSCATEGORY_VIDEO
    [W98CAM.Intf]    AddReg=W98CAM.Intf.AddReg
    [W98CAM.Intf.AddReg]
    HKR,,CLSID,,{17CCA71B-ECD7-11D0-B908-00A0C9223196}                       ; KsProxy
    HKR,,FriendlyName,,%VAIO.Desc%
    ```
    No PageOutWhenUnopened; no own `msvideo` SYSTEM.INI line (KSCAPTUR.Registration writes `MSVideo.VfWWDM=vfwwdm.drv`).
18. Keep matching on `USB\VID_04F2&PID_B172` (whole device), as today.

**E. Test order**
19. Device Manager: no Code 10; registry shows the interface keys [U location]; GraphEdit/AMCAP lists the
    FriendlyName under Video Capture Sources; AMCAP preview at each size.
20. Our capCreateCaptureWindow viewer: capDlgVideoSource -> select camera; capDlgVideoFormat -> RGB24 sizes;
    preview and capture.
21. NetMeeting 3.01: after selecting the camera once in a VfW Source dialog, check Tools > Options > Video sizes
    (Small/Medium/Large) and formats; add 128x96/352x288 or I420 only if NetMeeting needs them.
