#!/usr/bin/env bash
#
# Bootet den gebauten RV32-NoMMU-Kernel + Buildroot-Rootfs unter QEMU.
# Das ist der Funktionsbeweis: Kernel + uClibc-ng + BusyBox (FLAT) laufen als
# natives NoMMU-Linux. Es läuft hier auf der QEMU-'virt'-Maschine (CLINT/PLIC) —
# NICHT auf dem ESP32-P4, dem genau diese Standard-Peripherie fehlt.
#
# Voraussetzung: qemu-system-riscv32
#   Ubuntu/Debian:  sudo apt-get install qemu-system-riscv
#
# Beenden: Strg-A, dann X.

set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"

KERNEL="${HERE}/kernel/linux-6.12/arch/riscv/boot/Image"
ROOTFS="${HERE}/_buildroot/output/images/rootfs.cpio"

QEMU="${QEMU:-$(command -v qemu-system-riscv32 || true)}"
if [ -z "${QEMU}" ]; then
	echo "qemu-system-riscv32 nicht gefunden. Installiere: sudo apt-get install qemu-system-riscv" >&2
	exit 1
fi
[ -f "${KERNEL}" ] || { echo "Kernel fehlt: ${KERNEL} (erst Kernel bauen)" >&2; exit 1; }
[ -f "${ROOTFS}" ] || { echo "Rootfs fehlt: ${ROOTFS} (erst Buildroot bauen)" >&2; exit 1; }

exec "${QEMU}" -nographic -machine virt -bios none \
	-kernel "${KERNEL}" \
	-initrd "${ROOTFS}" \
	-append "console=ttyS0 earlycon" \
	-m 128M -no-reboot
