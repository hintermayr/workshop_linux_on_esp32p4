#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Flash the ESP-Hosted coprocessor firmware (WiFi station, SDIO transport)
# onto the on-module ESP32-C6 of the Waveshare ESP32-P4-Module-DEV-KIT.
#
# The C6 is NOT on either USB-C port. It is flashed over its own UART
# connector with a 3.3 V USB-UART adapter. Firmware = espressif/esp-hosted-mcu
# examples/wifi/sta/cp (esp32c6), commit fe99f6a -> matches our Linux host RPC.
#
# ── C6-UART-Stecker P2 ("C6_UART", SH1.0 4P, oben links) — aus dem Schaltplan ──
#   P2.1 TXD  = C6_U0TXD  -> Adapter RXD
#   P2.2 RXD  = C6_U0RXD  -> Adapter TXD      (TX/RX gekreuzt!)
#   P2.3 GNC  = GND       -> Adapter GND
#   P2.4 IO9  = C6_IO9    -> fuer Download auf GND bruecken
#   (KEIN VCC-Pin: Board ueber USB-C mit Strom versorgen.)
#
# Download-Modus (vor dem Flashen herstellen):
#   - IO9 (P2.4) mit GND (P2.3) bruecken, dann Board einschalten/reseten, und
#   - P4 in den Download-Modus: BOOT-Taste (Key2) halten + RST (Key1) druecken.
#   (Ein 4-poliger UART-Stecker hat keine Auto-Reset-Leitungen -> von Hand.)
#
# Nutzung:
#   ./flash-c6.sh                 # Port automatisch suchen, dann flashen
#   ./flash-c6.sh /dev/ttyUSB0    # expliziter Port
#   ./flash-c6.sh watch           # auf neuen Adapter warten, dann auto-flashen
#
set -uo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
B="${HERE}/build"
IDF="${IDF_PATH:-/home/mammut/esp/esp-idf-v5.5}"

for f in bootloader.bin partition-table.bin ota_data_initial.bin eh_cp_wifi_sta.bin; do
    [ -f "${B}/${f}" ] || { echo "FEHLT: ${B}/${f}" >&2; exit 1; }
done

# ESP-IDF-Umgebung (fuer esptool) laden, falls noch nicht aktiv
if ! python -m esptool version >/dev/null 2>&1; then
    # shellcheck disable=SC1091
    source "${IDF}/export.sh" >/dev/null 2>&1 || { echo "ESP-IDF env ($IDF) fehlt" >&2; exit 1; }
fi

write_flash() { # $1=port $2=baud $3=before
    python -m esptool --chip esp32c6 -p "$1" -b "$2" \
        --connect-attempts 2 --before "$3" --after hard_reset \
        write_flash --flash_mode dio --flash_size 4MB --flash_freq 80m \
        0x0     "${B}/bootloader.bin" \
        0x8000  "${B}/partition-table.bin" \
        0xd000  "${B}/ota_data_initial.bin" \
        0x10000 "${B}/eh_cp_wifi_sta.bin"
}

flash_ladder() { # $1=port ; probiert Reset/Baud-Kombis bis eine klappt
    local port="$1" combo baud before
    for combo in "460800 default_reset" "115200 default_reset" "115200 no_reset" "460800 no_reset"; do
        set -- $combo; baud="$1"; before="$2"
        echo ">>> Versuch: $port @ ${baud} before=${before}"
        if write_flash "$port" "$baud" "$before"; then
            echo "=== FLASH OK ($port @ $baud $before) ==="
            python -m esptool --chip esp32c6 -p "$port" -b "$baud" \
                --before no_reset --after hard_reset \
                verify_flash 0x10000 "${B}/eh_cp_wifi_sta.bin" \
                && echo "VERIFY OK" || echo "VERIFY ungenau (Flash galt als ok)"
            return 0
        fi
    done
    return 1
}

find_port() { # ersten plausiblen Adapter-Port ausgeben
    ls /dev/ttyUSB* 2>/dev/null | head -1 && return 0
    ls /dev/ttyACM* 2>/dev/null | head -1 && return 0
    return 1
}

MODE="${1:-auto}"

if [ "$MODE" = "watch" ]; then
    baseline="$(ls /dev/ttyUSB* /dev/ttyACM* 2>/dev/null | sort | tr '\n' ' ')"
    echo "Warte auf neuen UART-Port (C6-Adapter)... Baseline: ${baseline:-<keine>}"
    while true; do
        now="$(ls /dev/ttyUSB* /dev/ttyACM* 2>/dev/null | sort | tr '\n' ' ')"
        newp=""
        for p in $now; do case " $baseline " in *" $p "*) : ;; *) newp="$p";; esac; done
        if [ -n "$newp" ]; then
            echo "Neuer Port: $newp"
            flash_ladder "$newp" && exit 0
            echo "Noch kein Erfolg (Download-Modus/IO9->GND pruefen). Weiter beobachten..."
            baseline="$now"
        fi
        sleep 2
    done
fi

if [ "$MODE" = "auto" ]; then
    PORT="$(find_port)" || { echo "Kein /dev/ttyUSB*|ttyACM* gefunden. Adapter anstecken oder Port angeben." >&2; exit 1; }
    echo "Gefundener Port: $PORT"
else
    PORT="$MODE"
fi

flash_ladder "$PORT"
