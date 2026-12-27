#!/usr/bin/env bash
# Erzeugt die Waveshare-ESP32-P4-WIFI6-Touch-LCD-7B-DTS aus der Guition-Basis.
# Einziger funktionaler Unterschied: das DSI-Panel (EK79007 statt JD9165) ->
# der DSI-Knoten bekommt compatible "esp,esp32p4-dsi-ek79007", das der eine
# Kernel-Treiber zur Board-Auswahl auswertet. Alle Pins (Touch, C6-SDIO,
# Ethernet, USB) sind laut Waveshare-BSP identisch zum Guition-Board.
set -eu
cd "$(dirname "$0")/.."
base=dts/esp32p4-boot.dts
out=dts/esp32p4-waveshare7b.dts
sed -e 's#compatible = "esp,esp32p4-dsi";#compatible = "esp,esp32p4-dsi-ek79007";#' \
    -e 's#compatible = "waveshare,esp32p4-devkit", "espressif,esp32p4";#compatible = "waveshare,esp32p4-wifi6-touch-lcd-7b", "espressif,esp32p4";#' \
    "$base" > "$out"
echo "geschrieben: $out (aus $base)"
