# Variante 1 — ESP-IDF + FreeRTOS "Mini-OS"

Interaktive Shell über die Konsole auf dem **Waveshare ESP32-P4 Module DevKit**.
Zeigt FreeRTOS-Multitasking (Hintergrund-Heartbeat-Task) und bietet ein paar
Unix-artige Kommandos.

## Status
✅ Baut sauber mit ESP-IDF v5.4.3 (Target `esp32p4`), Binary ~254 KB.

## Bauen & Flashen
```bash
. ~/esp/esp-idf/export.sh          # IDF-Umgebung laden
cd esp-idf-freertos
idf.py set-target esp32p4          # nur einmal nötig
idf.py build
idf.py -p /dev/ttyACM0 flash monitor   # Port ggf. anpassen
```
Die Konsole läuft per Default über den **USB-Serial/JTAG** des P4 (USB-Port des
DevKits). Hast du stattdessen einen UART verdrahtet, stelle in
`idf.py menuconfig` → *Component config → ESP System Settings → Channel for
console output* auf UART um.

## Shell-Kommandos
Nach dem Boot erscheint der Prompt `p4>`. `Tab` vervollständigt, `help` listet alles.

| Befehl   | Wirkung                                             |
|----------|-----------------------------------------------------|
| `help`   | Alle Kommandos mit Kurzhilfe                         |
| `uname`  | SoC-/Kernel-Identität (Cores, Silicon-Rev, Flash)   |
| `free`   | Heap-Nutzung: internes RAM **und** PSRAM            |
| `ps`     | Laufende FreeRTOS-Tasks (Name, State, Prio, Stack)  |
| `uptime` | Zeit seit Boot                                      |
| `ip`     | Ethernet-Link + DHCP-Adresse (IP101/RMII)           |
| `sd`     | SD-Karte: Info + Dateiliste (`sd write` = Testdatei)|
| `reboot` | Board neu starten                                   |

## Ethernet + SD (verifiziert auf Hardware)
Beim Boot bringt die App automatisch **Ethernet** (IP101-PHY, RMII) hoch und holt
per **DHCP** eine Adresse, und mountet die **SD-Karte** (SDMMC 4-bit) unter
`/sdcard`. Verifizierte Ausgabe: `../book/assets/captures/freertos-console.txt`
(DHCP-Lease 192.168.30.92, SDHC 7564 MB, Schreibtest OK).

Board-Pins (Waveshare P4, = ESP-IDF-Defaults): Ethernet MDC=31/MDIO=52/REF_CLK=50,
TXD=34/35, TX_EN=49, RXD=29/30, CRS_DV=28, PHY-Reset=51, PHY-Adr=1.
SD: CLK=43, CMD=44, D0–D3=39–42, Power-Enable=45 (low).

## Dateien
- `main/main.c` — Banner, Heartbeat-Task, REPL-Setup
- `main/shell_cmds.c` — die Kommandos
- `sdkconfig.defaults` — Target P4, Konsole, FreeRTOS-Trace, PSRAM

## PSRAM-Hinweis
Das Waveshare-Modul trägt 32 MB PSRAM. `CONFIG_SPIRAM=y` ist gesetzt, mit
`CONFIG_SPIRAM_IGNORE_NOTFOUND=y`, damit das Board auch ohne erkanntes PSRAM
bootet. `free` zeigt, ob und wie viel PSRAM der Allocator einbindet.
