#!/usr/bin/env bash
# Erzeugt die Waveshare-ESP32-P4-WIFI6-Touch-LCD-7B-DTS aus der Guition-Basis.
# Funktionale Unterschiede:
#  1) DSI-Panel: EK79007 statt JD9165 -> der DSI-Knoten bekommt compatible
#     "esp,esp32p4-dsi-ek79007", das der eine Kernel-Treiber zur Board-Auswahl
#     auswertet. Alle Pins (Touch, C6-SDIO, Ethernet) sind laut Waveshare-BSP
#     identisch.
#  2) Konsole: Der Waveshare fuehrt die native USB des P4 als USB-HOST-Port
#     heraus -> keine USB-Serial-JTAG-Konsole am PC. Erreichbar ist nur UART0
#     (GPIO37/38) ueber den On-Board-CH343-USB-Bridge. Darum laeuft der
#     earlycon ueber UART0 statt ueber die USJ, mit keep_bootcon, damit der
#     komplette Kernel-Log (inkl. DSI-Bringup) ueber den CH343-Port kommt.
set -eu
cd "$(dirname "$0")/.."
base=dts/esp32p4-boot.dts
out=dts/esp32p4-waveshare7b.dts
sed -e 's#compatible = "esp,esp32p4-dsi";#compatible = "esp,esp32p4-dsi-ek79007";#' \
    -e 's#compatible = "waveshare,esp32p4-devkit", "espressif,esp32p4";#compatible = "waveshare,esp32p4-wifi6-touch-lcd-7b", "espressif,esp32p4";#' \
    -e 's#bootargs = "earlycon=esp32usj,mmio32,0x500d2000 keep_bootcon console=ttyUSJ0 ignore_loglevel";#bootargs = "earlycon=esp32uart,mmio32,0x500ca000,115200n8 keep_bootcon console=ttyUSJ0 ignore_loglevel";#' \
    "$base" > "$out"
echo "geschrieben: $out (aus $base)"
