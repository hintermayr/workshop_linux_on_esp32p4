# Weg A — ESP32-C6 adapterlos flashen (per P4, ESP-Hosted-SDIO-OTA)

**Zweck:** Unsere esp-hosted-mcu CP-WiFi-STA-Firmware (`eh_cp_wifi_sta.bin`) auf den
On-Board-ESP32-C6 bringen — **ohne** externen UART-Adapter, nur über den USB-C-Port
**"USB"** (H2, native P4-USB-JTAG). Danach kann unser NoMMU-Linux über `ethsta0`
WLAN (mammutnet) nutzen.

Das ist eine P4-esp-idf-Firmware (Espressif-Referenz `host_performs_slave_ota`,
esp_hosted 2.13.1), die den C6 über die bestehende SDIO-Verbindung per OTA neu flasht.

## ⚠️ WICHTIG — reversibel, aber destruktiv zum Linux-Boot

Dieser Flasher wird an den P4-App-Offset 0x10000 (plus Bootloader@0x2000,
Parttable@0x8000, otadata@0xd000) geschrieben — **er überschreibt damit unseren
NoMMU-Linux-Boot auf dem P4.** Kernel/dtb/rootfs bei 0x110000+ bleiben unberührt.
Nach dem C6-Flash **Linux wieder herstellen** (Schritt 4). Alle Images liegen vor,
der Vorgang ist vollständig reversibel.

**Nur ausführen, wenn:** Board am USB-"USB"-Port, und du den Reflash gerade willst.

## Voraussetzungen (alles erfüllt/board-unabhängig vorbereitet)

- [x] Flasher gebaut: `build/host_performs_slave_ota.bin` (idf.py build, rc=0)
- [x] Slave-FW `eh_cp_wifi_sta.bin` in `components/ota_partition/slave_fw_bin/`
      → wird bei `idf.py flash` nach `slave_fw`@0x5F0000 geschrieben
- [x] SDIO-Konfig = erprobtes graphics_esp32/firmware-p4 (CLK18/CMD19/D0-3=14-17,
      Reset GPIO54 active-HIGH, 4-bit, 40 MHz)
- [x] Linux-Restore-Images vorhanden (siehe ../flash-all.sh)

## Ablauf am Board

### 1. P4 in Download-Modus + Port finden
Board am **"USB"**-Port (native USB-JTAG, 303a:1001) anstecken; ggf. BOOT(Key2)+RST(Key1).
Port meist `/dev/ttyACM0`.

### 2. Flasher + Slave-FW auf den P4 schreiben
```bash
cd nommu-linux/c6-ota-flasher
source ~/esp/esp-idf-v5.5/export.sh
idf.py -p /dev/ttyACM0 flash      # schreibt Host-App UND slave_fw@0x5F0000
```

### 3. Serielle Ausgabe beobachten — das ist der eigentliche Test
```bash
idf.py -p /dev/ttyACM0 monitor    # oder: python -m esptool ... ; screen /dev/ttyACM0 115200
```
Erwartet:
- `ESP-Hosted initialized successfully` + Slave-FW-Version
- `OTA ...` Chunks, dann `OTA completed successfully!`
- Bei alter Slave-FW (<v2.6.0): „activate not required" → C6 bootet neue FW selbst.

**Mögliche Fehlbilder (ehrlich, unbewiesen bis hier getestet):**
- Hängt/Timeout bei `eh_host_connect_to_slave` → Werks-C6 spricht kein esp_hosted-2.x →
  **Weg A nicht möglich, auf Weg B (UART-Adapter) wechseln.**
- `ota_begin`/`ota_write` Fehler → Werks-FW ohne OTA-Handler → ebenfalls Weg B.

### 4. Linux auf dem P4 WIEDERHERSTELLEN (immer nach dem C6-Flash!)
```bash
cd ..                             # nommu-linux/
./flash-all.sh --romfs /dev/ttyACM0
```
Schreibt Bootloader/Parttable/Shim/Kernel/dtb/rootfs zurück → Board bootet wieder Linux.

### 5. WLAN testen (wenn C6-Flash geklappt hat)
Board bootet Linux, esp-hosted-mcu-Treiber findet jetzt eine passende rel-3-CP-FW:
```bash
ip link set ethsta0 up
udhcpc -i ethsta0                 # oder unser Control-Client für SSID/PW mammutnet
```

## Wenn Weg A scheitert
Kein Problem — die Firmware ist identisch zu Weg B. Dann UART-Adapter + SH1.0-Kabel an P2
besorgen und `../c6-firmware/flash-c6.sh` nutzen (erprobter ROM-Download-Pfad).
