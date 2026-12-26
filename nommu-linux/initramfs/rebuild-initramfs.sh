#!/bin/sh
# Rebuild the variant-3 (NoMMU-Linux) initramfs from the durable staging tree.
#
# Why this exists: the kernel's CONFIG_INITRAMFS_SOURCE points at
#   nommu-linux/initramfs/rootfs_direct.cpio
# and that cpio must contain REAL char device nodes /dev/console (c 5 1) and
# /dev/null (c 1 3). A non-root `find | cpio` cannot create char nodes, so we
# repack inside fakeroot. The staging tree (rootfs_staging/) holds everything
# else (busybox order-7 build, /init, inittab, S40network auto-DHCP, etc.).
#
# Usage:
#   ./rebuild-initramfs.sh                 # repack rootfs_staging -> rootfs_direct.cpio
#   BUSYBOX=/path/to/busybox ./rebuild-initramfs.sh   # also swap in a new busybox
#
# After running, rebuild the kernel (make Image) so the new cpio is embedded.

set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
STAGE="$HERE/rootfs_staging"
OUT="$HERE/rootfs_direct.cpio"

[ -d "$STAGE" ] || { echo "missing staging dir: $STAGE"; exit 1; }
command -v fakeroot >/dev/null || { echo "fakeroot not installed"; exit 1; }

if [ -n "$BUSYBOX" ]; then
	[ -f "$BUSYBOX" ] || { echo "BUSYBOX not found: $BUSYBOX"; exit 1; }
	cp "$BUSYBOX" "$STAGE/bin/busybox"
	echo "swapped in busybox: $BUSYBOX ($(wc -c <"$BUSYBOX") bytes)"
fi

cd "$STAGE"
fakeroot sh -c '
	rm -f dev/console dev/null
	mknod dev/console c 5 1
	mknod dev/null    c 1 3
	chmod 4755 bin/busybox
	chmod 755  etc/init.d/S40network init
	find . | cpio -o -H newc -R 0:0 2>/dev/null > "'"$OUT"'"
'
echo "wrote $OUT ($(wc -c <"$OUT") bytes)"
echo "now rebuild the kernel: (cd ../kernel/linux-6.12 && make -j\$(nproc) Image) with ARCH/CROSS_COMPILE set"
