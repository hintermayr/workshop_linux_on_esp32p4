# C6 flashen → WiFi (mammutnet) — Runbook

Stand 2026-12-23. Alles Software-seitige ist fertig; es fehlt nur die physische
UART-Verbindung zum C6. Dieses Runbook führt von „Adapter anstecken" bis
`ethsta0` ist mit **mammutnet** verbunden.

## Warum überhaupt flashen?
Die Werks-C6-FW spricht unser esp-hosted-RPC **nicht** — bewiesen per Minimal-Client
(`/dev/esps0`): gesendete RPC-Bytes kamen **byteidentisch** zurück (Echo, kein
`Resp`). Der Linux-Treiber bringt zwar `ethsta0`/`ethap0`/`/dev/esps0` + TX-Datapath
hoch (No-Flash-Weg), aber ohne passende Slave-FW kann der C6 WPA2/Connect nicht
ausführen. Fix = passende Slave-FW flashen (gleicher Repo-Commit `fe99f6a` → RPC passt).

## Firmware (fertig gebaut, verifiziert)
`build/` — aus `esp-hosted-mcu-src/examples/wifi/sta/cp` (esp32c6, SDIO, WiFi-STA):
- `bootloader.bin` → 0x0
- `partition-table.bin` → 0x8000   (OTA-4M: ota_0 @0x10000 = 1792K)
- `ota_data_initial.bin` → 0xd000
- `eh_cp_wifi_sta.bin` (≈1.03 MB, passt in ota_0) → 0x10000
- App-Stempel: `fe99f6a-dirty` (= Host-RPC-Stand)

## Hardware, die du brauchst
1. **3,3-V-USB-UART-Adapter** (CP2102 / CH340 / FT232RL auf 3,3 V — **kein 5 V!**).
2. **SH1.0-4P-Kabel** (JST SH 1,0 mm, 4-polig) für den winzigen `C6_UART`-Stecker P2.
3. 3 Jumper + 1 Brücken-Draht.

## Verkabelung — C6_UART-Stecker `P2` (oben links, Silkscreen „C6_UART")
Aus dem offiziellen Schaltplan (KEIN VCC-Pin → Board per USB-C versorgen):

| P2-Pin | Aufdruck | Signal              | an Adapter |
|-------:|:---------|:--------------------|:-----------|
| 1      | TXD      | C6_U0TXD (C6 sendet)| **RXD**    |
| 2      | RXD      | C6_U0RXD (C6 empf.) | **TXD**    |
| 3      | GNC      | GND                 | **GND**    |
| 4      | IO9      | C6_IO9 (Strap)      | → **GND**  |

TX/RX gekreuzt. Für Download-Modus **IO9 (P2.4) mit GND (P2.3) brücken**.

## Download-Modus herstellen
1. Board über USB-C mit Strom (egal welcher Port).
2. **IO9 ↔ GND** am P2 brücken.
3. **P4 in Download-Modus**: BOOT (Key2) halten + RST (Key1) kurz drücken, BOOT loslassen.
   (Grund: der P4 soll nicht gleichzeitig den SDIO-Bus/den C6 bedienen.)
   RISIKO/offen: C6-EN liegt an P4-GPIO54; ob der C6 im P4-Download-Modus enabled
   bleibt, ist nicht 100% verifiziert. Falls esptool den C6 nicht findet, zuerst
   ohne P4-Download-Modus probieren (nur IO9→GND + RST), dann mit.

## Flashen (ein Kommando)
```sh
cd nommu-linux/c6-firmware
./flash-c6.sh            # Port automatisch suchen + Reset/Baud-Leiter + Verify
# oder:  ./flash-c6.sh /dev/ttyUSB0
# oder:  ./flash-c6.sh watch   # auf das Anstecken warten und dann auto-flashen
```
Erwartung: `write_flash` läuft durch, danach `VERIFY OK`.

## Nach dem Flash: C6 normal booten
IO9↔GND-Brücke **entfernen**, Board reseten (RST) → C6 bootet die neue esp-hosted-FW.
P4-Board neu booten (unser Linux). `dmesg` sollte jetzt den Slave sauber melden
(Capabilities/WLAN/„Slave up"), diesmal mit echtem RPC statt Echo.

## WiFi hochbringen (auf dem P4, in Linux)
```sh
# Control-Client (Minimal oder Beispiel) führt die RPC-Sequenz aus:
#   wifi_init → set_mode(STA) → set_config(ssid=mammutnet, pw=…) → start → connect
ip link set ethsta0 up
udhcpc -i ethsta0          # IP von mammutnet holen
ping -I ethsta0 1.1.1.1
```
SSID `mammutnet`, PW `<WLAN-PASSWORT>`. `ethsta0` bekommt MAC+Carrier erst,
wenn der C6 per RPC assoziiert ist.

## Troubleshooting
- esptool findet C6 nicht → Adapter ist 3,3 V? TX/RX gekreuzt? IO9→GND aktiv beim
  Power-on/RST? Baud auf 115200 senken (`./flash-c6.sh /dev/ttyUSB0`, Leiter probiert das).
- `write: No such device` am `/dev/esps0` → Slave-State < READY; Board frisch reseten.
- Board RAM-arm (~21 MB, tmpfs, keine Compaction): Client bei frischem Boot laufen lassen.
```
```
