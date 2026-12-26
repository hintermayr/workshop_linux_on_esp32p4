#!/bin/sh
# Rebuild the read-only flash romfs and (optionally) flash it to the rootfs
# partition (offset 0x720000). Requires genromfs (the NuttX toolchain ships one).
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
GENROMFS=${GENROMFS:-/home/mammut/C_programs/native_linux_esp32-p4/nuttx-os/.tools/kconfig-frontends/usr/bin/genromfs}
OUT="$HERE/flash-rootfs.romfs"
"$GENROMFS" -f "$OUT" -V p4rofs -d "$HERE/content"
echo "built $OUT ($(wc -c <"$OUT") bytes; must stay < 65536 for the 64 KiB shim map window)"
if [ "$1" = "flash" ]; then
    . ~/esp/esp-idf/export.sh >/dev/null 2>&1
    python -m esptool --chip esp32p4 -p /dev/ttyACM0 -b 460800 --after no_reset \
        write_flash 0x720000 "$OUT"
fi
