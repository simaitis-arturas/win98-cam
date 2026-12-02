# win98-cam: camera driver for Windows 98 SE

A driver that makes a USB camera a Windows 98 SE video capture device, and
a program to use it. Written for the Sony VAIO VPCW11S1E's built-in camera
(Chicony, USB 04F2:B172). Unofficial: not made or supported by Chicony,
Sony or Microsoft.

| Folder | What | State |
|---|---|---|
| `win98/` | the Windows side of `W98CAM.SYS`: a Stream Class (STREAM.SYS) minidriver with one capture pin, and Windows 98's USB (`usb98.c`); its INF | works on the VAIO |
| `uvc/` | USB Video Class cameras: descriptors, probe / commit, payloads into frames (`uvc.c`), and the camera type (`uvc_cam.c`) | host-tested against a simulated camera |
| `cam/` | `cam.h`, the line between the Windows side and a camera type; `yuy2.c`, the pictures programs get (RGB24, I420) | |
| `viewer/` | `CAMERA.EXE`: live picture, pictures and video from any Video for Windows camera | works on the VAIO |
| `docs/KS-NOTES.md` | the sources for every choice in the driver | |
| `kit/README.TXT` | the text that goes next to the driver | |
| `tools/` | `pefix.py`, `check_imports.py`, `check_layers.sh` | |

Video for Windows programs (NetMeeting, CAMERA.EXE) use the camera through
Windows' "Microsoft WDM Image Capture"; DirectShow programs see it
directly. Uncompressed (YUY2) cameras only: one that sends nothing but MJPEG
gives no picture.

## Layers

The same way as the network drivers in win98-net and the card readers in win98-card:

    win98/stream.c     Windows 98's video capture (STREAM.SYS): picture
                       formats, the waiting reads, picture controls as KS
                       properties, the values DevScan reads from the registry
    ------------------------------------------------------- cam/cam.h
    uvc/uvc_cam.c      a USB Video Class camera: its sizes and controls,
                       probe / commit, the bandwidth it needs, frames
    uvc/uvc.c          descriptors, the probe block, payload headers
    ---------------------------------------------------- win98/usb98.h
    win98/usb98.c      Windows 98's USB: descriptors, class requests,
                       alternate settings, isochronous transfers

- **Another UVC camera** needs nothing new; the driver already accepts any,
  as "USB Video Camera" (untested on anything but the VAIO's).
- **A camera that is not UVC** (the older vendor-specific webcams) is a new
  camera type: a folder like `uvc/` implementing `cam.h` on top of
  `usb98.h`. The Windows side stays as it is.
- **MJPEG cameras** would need a JPEG decoder in the camera type, turning
  frames into YUY2 before `cam_frame`.

`tools/check_layers.sh` fails the build if `win98/` or `cam/yuy2.*` name a
camera type, or if `uvc/` calls Windows itself.

## Build

    ./build.sh [outdir]

runs the host tests, then builds `W98CAM.SYS`, `W98CAM.INF` and
`CAMERA.EXE` (default: `build/`). Needs `clang`, `python3`, `perl` and
`mingw-w64` (`i686-w64-mingw32-gcc` with its DDK headers).

The tests:
- `uvc/tests/test_uvc.c`: descriptors, controls, probe / commit, frame assembly;
- `uvc/tests/test_cam.c`: the camera type against a simulated camera behind a
  stand-in for `usb98.h` (sizes and controls, the setting it picks, frames
  from packets, lost packets, starting and stopping, failures);
- `cam/tests/test_yuy2.c`: RGB24, I420 and BMP from YUY2.

The Windows side (`win98/`) is not host-tested: only the VAIO runs it. The
build checks that the driver imports only what Windows 98 SE exports
(`tools/check_imports.py`).

## What is not here

`SETUP.EXE`, which installs this on the computer, is in the
[win98-pc](https://github.com/simaitis-arturas/win98-pc) repository, which keeps the built files from here
(`machines/<model>/win98-cam/`). No vendor file is in this repository, and
none may be added.

## Licence

MIT: see `LICENSE`.
