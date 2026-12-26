#!/usr/bin/env bash
#
# Holt Buildroot neben dieses Projekt (keine Binaries im Repo) und zeigt, wie
# man es mit dem External-Tree aus diesem Verzeichnis koppelt.
#
# Das baut NOCH KEIN bootfähiges Linux — es richtet nur die Userspace-
# Toolchain-Umgebung (RV32 NoMMU / musl) ein. Siehe ../README.md, Blocker 2/3.

set -euo pipefail

# 2026.02.3 = LTS mit host-m4 1.4.21 (nötig für GCC-15-Hosts wie Ubuntu 25.x).
BR_VERSION="${BR_VERSION:-2026.02.3}"
HERE="$(cd "$(dirname "$0")/.." && pwd)"
DEST="${HERE}/_buildroot"

if [ -d "${DEST}" ]; then
	echo "Buildroot liegt schon in ${DEST}"
else
	echo "Klone Buildroot ${BR_VERSION} nach ${DEST} ..."
	git clone --depth 1 --branch "${BR_VERSION}" \
		https://github.com/buildroot/buildroot.git "${DEST}"
fi

cat <<EOF

Fertig. Nächste Schritte (manuell, bewusst nicht automatisiert):

  cd ${DEST}
  # Fertiger Defconfig (RV32 NoMMU, uClibc-ng, FLAT):
  make BR2_EXTERNAL=${HERE}/buildroot_ext \
       BR2_DEFCONFIG=${HERE}/buildroot_ext/board/esp32p4/nommu_rv32_defconfig defconfig
  make

Hinweis: RISC-V kennt in GCC KEIN FDPIC -> bei NoMMU nur FLAT-Binärformat,
und FLAT geht nur mit uClibc-ng (musl braucht eine MMU).

Das erzeugt eine RV32-NoMMU-Toolchain + Rootfs. Der KERNEL-Teil (eigener
SYSTIMER-/irqchip-Treiber, Device-Tree, Boot-Shim) fehlt weiterhin und ist
die eigentliche Portierungsarbeit.
EOF
