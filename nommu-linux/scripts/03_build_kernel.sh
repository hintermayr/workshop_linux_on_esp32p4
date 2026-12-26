#!/usr/bin/env bash
#
# Baut einen Mainline-Linux 6.12 als RV32 / NoMMU / M-Mode.
# Erzeugt vmlinux + arch/riscv/boot/Image. Diese Konfig BOOTET unter QEMU 'virt'
# (siehe 02_qemu_boot.sh), aber NICHT auf dem ESP32-P4 (CLINT/PLIC/SBI fehlen dort).
#
# Nutzt die RV32-uClibc-ng-Toolchain aus dem Buildroot-Build (scripts/01…).

set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
KDIR="${HERE}/kernel/linux-6.12"
BR="${HERE}/_buildroot"
CC_PREFIX="riscv32-buildroot-linux-uclibc-"

[ -d "${KDIR}" ] || { echo "Kernelquelle fehlt: ${KDIR}" >&2; echo "Erst herunterladen: siehe README." >&2; exit 1; }
[ -x "${BR}/output/host/bin/${CC_PREFIX}gcc" ] || { echo "RV32-Toolchain fehlt — erst scripts/01_fetch_buildroot.sh + 'make' laufen lassen." >&2; exit 1; }

export PATH="${BR}/output/host/bin:${PATH}"
export ARCH=riscv
export CROSS_COMPILE="${CC_PREFIX}"

cd "${KDIR}"

# Basis: generische NoMMU-M-Mode-Konfig, dann auf 32-bit umstellen.
make nommu_virt_defconfig
./scripts/config -e NONPORTABLE -e ARCH_RV32I -d ARCH_RV64I -e RISCV_M_MODE \
                 -e SERIAL_ESP32_EARLYCON   # P4-earlycon-Treiber mitbauen
make olddefconfig

make -j"$(nproc)"

echo
echo "Fertig:"
ls -la vmlinux arch/riscv/boot/Image
echo "Testboot:  ${HERE}/scripts/02_qemu_boot.sh"
