#!/usr/bin/env bash
# Reproducible end-to-end build of every variant-3 (NoMMU-Linux) flash artifact,
# straight from the current tree, with a verification summary (sizes + sha256).
# Does NOT flash anything. See BUILD.md for the flash offsets and commands.
#
# Usage:  ./build-all.sh
set -u

cd "$(dirname "$0")" || exit 1          # nommu-linux/
ROOT=$PWD
LOGDIR=$ROOT/logs; mkdir -p "$LOGDIR"
BUILDLOG=$LOGDIR/build-all.log
: > "$BUILDLOG"

TC=$ROOT/_buildroot/output/host/bin
export PATH=$TC:$PATH
export ARCH=riscv CROSS_COMPILE=riscv32-buildroot-linux-uclibc-

KIMAGE=kernel/linux-6.12/arch/riscv/boot/Image
CPIO=initramfs/rootfs_direct.cpio
SHIMBIN=loader/esp-idf-shim/build/p4_linux_boot_shim.bin

# SDMMC target: default = C6 WiFi co-processor. Build the microSD variant with
#   SD_BUILD=1 ./build-all.sh
# One DW-MSHC + single-slot dw_mmc -> exactly one target per build (switchable).
# See docs/2026-12-23-sd-card-bringup-plan.md.
SD_BUILD=${SD_BUILD:-0}
if [ "$SD_BUILD" = "1" ]; then
  DTSRC=dts/esp32p4-boot-sd.dts;  DTB=dts/esp32p4-boot-sd.dtb;  SHIM_SDFLAG="-DSHIM_TARGET_SD=1"
else
  DTSRC=dts/esp32p4-boot.dts;     DTB=dts/esp32p4-boot.dtb;     SHIM_SDFLAG="-DSHIM_TARGET_SD=0"
fi

say()  { echo "$*" | tee -a "$BUILDLOG"; }
step() { say ""; say "=== $* ==="; }
fail() { say "BUILD FAIL: $*"; exit 1; }

say "variant-3 build-all  $(date '+%F %T')"
say "root: $ROOT"

step "1/5 toolchain"
command -v "${CROSS_COMPILE}gcc" >/dev/null || fail "cross gcc not in $TC"
command -v dtc >/dev/null || fail "dtc not found (expected in $TC)"
say "$(${CROSS_COMPILE}gcc --version | head -1)"
say "$(dtc --version 2>&1 | head -1)"

step "2/5 initramfs (repack rootfs_staging -> cpio)"
( cd initramfs && ./rebuild-initramfs.sh ) >>"$BUILDLOG" 2>&1 || fail "initramfs"
say "cpio: $(ls -l "$CPIO" | awk '{print $5}') bytes"

step "3/5 kernel Image (embeds the cpio)"
make -C kernel/linux-6.12 -j"$(nproc)" Image >>"$BUILDLOG" 2>&1 || fail "kernel"
say "Image built"

step "4/5 device tree blob  (target: $([ "$SD_BUILD" = 1 ] && echo microSD || echo C6))"
dtc -I dts -O dtb -o "$DTB" "$DTSRC" >>"$BUILDLOG" 2>&1 || fail "dtb"
say "dtb built from $DTSRC -> $DTB"
# Also build the Waveshare ESP32-P4-WIFI6-Touch-LCD-7B DTB (EK79007 panel); the
# kernel Image is the same, only this DTB differs. Flash it with
# ./flash-all.sh --board waveshare7b
if [ "$SD_BUILD" != "1" ]; then
  ./tools/make-waveshare-dts.sh >>"$BUILDLOG" 2>&1 || fail "waveshare dts"
  dtc -I dts -O dtb -o dts/esp32p4-waveshare7b.dtb dts/esp32p4-waveshare7b.dts >>"$BUILDLOG" 2>&1 || fail "waveshare dtb"
  say "dtb built: dts/esp32p4-waveshare7b.dtb (Waveshare 7B, EK79007)"
fi

step "5/5 boot shim (ESP-IDF)  [$SHIM_SDFLAG]"
if [ -f "$HOME/esp/esp-idf/export.sh" ]; then
  ( . "$HOME/esp/esp-idf/export.sh" >/dev/null 2>&1 \
      && cd loader/esp-idf-shim && idf.py $SHIM_SDFLAG build ) >>"$BUILDLOG" 2>&1 \
    && say "shim built" || fail "shim (see $BUILDLOG)"
else
  say "WARN: ~/esp/esp-idf/export.sh not found; skipped shim build"
fi

step "artifacts"
ok=1
for f in "$SHIMBIN" "$KIMAGE" "$DTB" "$CPIO"; do
  if [ -f "$f" ]; then
    sz=$(stat -c%s "$f" 2>/dev/null)
    sha=$(sha256sum "$f" 2>/dev/null | cut -c1-16)
    printf '  %-56s %9s B  %s\n' "$f" "$sz" "$sha" | tee -a "$BUILDLOG"
  else
    say "  MISSING: $f"; ok=0
  fi
done

say ""
[ "$ok" = 1 ] && say "BUILD OK — all artifacts present. (Nothing flashed; see BUILD.md §6.)" \
             || fail "one or more artifacts missing"
