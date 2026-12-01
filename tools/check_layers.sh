#!/bin/sh
# The layers stay apart (README.md, "Layers"):
#  - the Windows side (win98/) and the pictures (cam/yuy2.*) name no camera
#    type: no UVC, no camera's IDs;
#  - the camera type (uvc/) calls nothing of Windows: no Windows header, no
#    kernel or USBD call, no NTSTATUS. Its USB goes through win98/usb98.h.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
bad=0
if grep -n -E '#include "uvc|\buvc_[a-z_]+\(|\bUVC_|04F2|B172|Chicony' \
        "$root"/win98/*.c "$root"/win98/*.h "$root"/cam/yuy2.c "$root"/cam/yuy2.h; then
    echo "check_layers: the Windows side names a camera type (above)" >&2
    bad=1
fi
if grep -n -E '#include <|\b(Ke|Io|Ex|Zw|Rtl|Usbd|USBD_|Ob|Ps)[A-Z][A-Za-z]*\(|NTSTATUS|\bSTATUS_[A-Z]' \
        "$root"/uvc/*.c "$root"/uvc/*.h; then
    echo "check_layers: the camera type calls Windows itself (above): that belongs in win98/" >&2
    bad=1
fi
exit $bad
