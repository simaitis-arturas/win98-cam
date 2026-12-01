#!/bin/sh
# Build the camera pieces for Windows 98 and run the host tests:
#
#   W98CAM.SYS + W98CAM.INF   the camera driver: win98/ (stream class, USB) with
#                             one camera type, uvc/ (USB Video Class)
#   README.TXT                the text that goes next to the driver
#   CAMERA.EXE                the camera program: live picture, pictures, video (VfW)
#
#   ./build.sh [outdir]       default outdir: ./build
#
# Needs: i686-w64-mingw32-gcc (brew install mingw-w64), clang, python3, perl.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
tools=$here/tools
out=${1:-$here/build}
mkdir -p "$out"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# ---- the layers stay apart
"$tools/check_layers.sh"

# ---- host tests: UVC descriptors, probe/commit and frame assembly; the UVC
#      camera type against a simulated camera; YUY2 pictures
clang -O1 -Wall -Wextra -I"$here/uvc" -o "$work/test_uvc" "$here/uvc/tests/test_uvc.c" "$here/uvc/uvc.c"
"$work/test_uvc"
clang -O1 -Wall -Wextra -I"$here/uvc" -I"$here/cam" -I"$here/win98" -o "$work/test_cam" \
      "$here/uvc/tests/test_cam.c" "$here/uvc/uvc_cam.c" "$here/uvc/uvc.c"
"$work/test_cam"
clang -O1 -Wall -Wextra -I"$here/cam" -o "$work/test_yuy2" "$here/cam/tests/test_yuy2.c" "$here/cam/yuy2.c"
"$work/test_yuy2"

CC=i686-w64-mingw32-gcc
ddk=""
for d in $(echo | $CC -xc -E -v - 2>&1 | sed -n '/^#include <...> search starts here:/,/^End of search list./p' | grep '^ '); do
    [ -f "$d/ddk/ntddk.h" ] && ddk="$d/ddk" && break
done
[ -n "$ddk" ] || { echo "mingw DDK headers (ddk/ntddk.h) not found" >&2; exit 1; }

# ---- the driver: freestanding WDM PE, imports from NTOSKRNL / HAL / USBD / STREAM only
KCFLAGS="-Os -march=i486 -mno-sse -mno-mmx -ffreestanding -fno-builtin
         -fno-stack-protector -fno-asynchronous-unwind-tables -fno-ident -fno-jump-tables -fno-zero-initialized-in-bss
         -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -I$ddk
         -I$here/win98 -I$here/cam -I$here/uvc"
i686-w64-mingw32-dlltool -d "$here/win98/usbd98.def" -l "$work/libusbd98.a"
i686-w64-mingw32-dlltool -k -d "$here/win98/stream98.def" -l "$work/libstream98.a"
objs=
for f in win98/stream.c win98/usb98.c cam/yuy2.c uvc/uvc_cam.c uvc/uvc.c; do
    o="$work/$(basename "$f" .c).o"
    # shellcheck disable=SC2086
    $CC $KCFLAGS -c "$here/$f" -o "$o"
    objs="$objs $o"
done
# shellcheck disable=SC2086
$CC -nostdlib -nostartfiles -shared \
    -Wl,--subsystem,native -Wl,--entry,_DriverEntry@8 \
    -Wl,--image-base,0x10000 -Wl,--file-alignment,0x200 -Wl,--section-alignment,0x1000 \
    -Wl,--no-insert-timestamp -Wl,--disable-auto-import -Wl,--exclude-all-symbols -Wl,--strip-all \
    -o "$work/W98CAM.SYS" $objs "$work/libstream98.a" "$work/libusbd98.a" \
    -lntoskrnl -lhal -lgcc
python3 -I "$tools/pefix.py" "$work/W98CAM.SYS" --only-import NTOSKRNL.EXE HAL.DLL USBD.SYS STREAM.SYS
python3 -I "$tools/check_imports.py" "$work/W98CAM.SYS"
cp "$work/W98CAM.SYS" "$out/"
perl -pe 's/\r?\n/\r\n/' "$here/win98/W98CAM.INF" > "$out/W98CAM.INF"
perl -pe 's/\r?\n/\r\n/' "$here/kit/README.TXT" > "$out/README.TXT"     # goes next to the driver
# no .bss section: the driver has never had one (everything is in .data)
if i686-w64-mingw32-objdump -h "$work/W98CAM.SYS" | grep -q ' \.bss '; then
    echo "W98CAM.SYS has a .bss section" >&2
    exit 1
fi

# ---- CAMERA.EXE: the camera program (any Video for Windows camera), no C runtime
UCFLAGS="-Os -march=i586 -mno-sse -mno-mmx -fno-stack-protector -fno-asynchronous-unwind-tables
         -mno-stack-arg-probe -fno-builtin -Wall -Wextra -Wno-unused-parameter
         -DWINVER=0x0400 -D_WIN32_WINNT=0x0400"
printf '1 ICON "%s/viewer/camera.ico"\n' "$here" > "$work/camera.rc"
i686-w64-mingw32-windres "$work/camera.rc" -O coff -o "$work/camera_res.o"
# shellcheck disable=SC2086
$CC $UCFLAGS -DRT_GUI -Wno-cast-function-type -o "$out/CAMERA.EXE" "$here/viewer/src/camera.c" \
    "$here/common/rt.c" "$work/camera_res.o" \
    -nostdlib -mwindows -Wl,--subsystem,windows:4.0 -Wl,--major-os-version,4 -Wl,--minor-os-version,0 \
    -Wl,--disable-dynamicbase -Wl,--disable-nxcompat -Wl,--no-insert-timestamp -Wl,--strip-all -e _WinMainCRTStartup \
    -lavicap32 -lshell32 -ladvapi32 -lgdi32 -luser32 -lkernel32 -lgcc
ls -l "$out/W98CAM.SYS" "$out/W98CAM.INF" "$out/README.TXT" "$out/CAMERA.EXE"
