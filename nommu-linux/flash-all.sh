#!/usr/bin/env bash
# One-shot flash of the variant-3 (NoMMU-Linux) artifacts to the ESP32-P4.
# Pairs with ./build-all.sh. Flashes exactly the offsets documented in BUILD.md
# §6. Requires ESP-IDF (for esptool) and the board on a serial port.
#
# Usage:
#   ./flash-all.sh [PORT] [--romfs]     # PORT defaults to /dev/ttyACM0
#   ./flash-all.sh --kernel-only [PORT] # just kernel+dtb (shim unchanged)
#
#   --romfs        also flash the read-only flash-romfs at 0x720000
#   --kernel-only  faster iteration: write only Image (0x110000) + dtb (0x710000)
set -u

cd "$(dirname "$0")" || exit 1          # nommu-linux/
PORT=/dev/ttyACM0
ROMFS=0
KONLY=0
for a in "$@"; do
  case "$a" in
    --romfs)        ROMFS=1 ;;
    --kernel-only)  KONLY=1 ;;
    /dev/*)         PORT=$a ;;
    *) echo "unknown arg: $a" >&2; exit 2 ;;
  esac
done

L=loader/esp-idf-shim/build
KIMAGE=kernel/linux-6.12/arch/riscv/boot/Image
# SDMMC target DTB: default = C6. microSD build: SD_BUILD=1 (matches build-all.sh).
if [ "${SD_BUILD:-0}" = "1" ]; then DTB=dts/esp32p4-boot-sd.dtb; else DTB=dts/esp32p4-boot.dtb; fi
ROMIMG=flash-romfs/flash-rootfs.romfs

need() { [ -f "$1" ] || { echo "missing artifact: $1 (run ./build-all.sh first)" >&2; exit 1; }; }

[ -f "$HOME/esp/esp-idf/export.sh" ] || { echo "ESP-IDF not found at ~/esp/esp-idf" >&2; exit 1; }
# shellcheck disable=SC1090
. "$HOME/esp/esp-idf/export.sh" >/dev/null 2>&1 || { echo "esp-idf export failed" >&2; exit 1; }

ESPTOOL="python -m esptool --chip esp32p4 -p $PORT -b 460800"

if [ "$KONLY" = 1 ]; then
  need "$KIMAGE"; need "$DTB"
  echo "flashing kernel + dtb only on $PORT ..."
  $ESPTOOL --after no_reset write_flash 0x110000 "$KIMAGE" 0x810000 "$DTB"
  exit $?
fi

need "$L/bootloader/bootloader.bin"
need "$L/partition_table/partition-table.bin"
need "$L/p4_linux_boot_shim.bin"
need "$KIMAGE"; need "$DTB"

ARGS=( 0x2000   "$L/bootloader/bootloader.bin"
       0x8000   "$L/partition_table/partition-table.bin"
       0x10000  "$L/p4_linux_boot_shim.bin"
       0x110000 "$KIMAGE"
       0x810000 "$DTB" )
if [ "$ROMFS" = 1 ]; then need "$ROMIMG"; ARGS+=( 0x820000 "$ROMIMG" ); fi

echo "flashing full image on $PORT (romfs=$ROMFS) ..."
$ESPTOOL write_flash "${ARGS[@]}"
