#!/usr/bin/env bash
# Umgebung für den NuttX-Build auf dem Waveshare ESP32-P4 Module DevKit.
#   Nutzung:  source nuttx-os/env.sh
#
# Bindet ein:
#   - lokal entpacktes kconfig-frontends (kein sudo nötig)
#   - die RISC-V-Toolchain aus ESP-IDF (riscv32-esp-elf)

_THIS="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

# kconfig-frontends (lokal ins Projekt entpackt)
export PATH="${_THIS}/.tools/kconfig-frontends/usr/bin:${PATH}"
export LD_LIBRARY_PATH="${_THIS}/.tools/kconfig-frontends/usr/lib/x86_64-linux-gnu:${LD_LIBRARY_PATH:-}"

# RISC-V-Toolchain aus ESP-IDF
if [ -z "${IDF_PATH:-}" ]; then
    # shellcheck disable=SC1090
    source "${HOME}/esp/esp-idf/export.sh" >/dev/null 2>&1 || true
fi
# riscv32-esp-elf-gcc liegt nach dem IDF-Export bereits im PATH.

echo "NuttX-Env bereit:"
echo "  kconfig-conf : $(command -v kconfig-conf || echo FEHLT)"
echo "  riscv gcc    : $(command -v riscv32-esp-elf-gcc || echo FEHLT)"
