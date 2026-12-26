# WLAN über ESP32-C6 (ESP-Hosted) unter NoMMU-Linux — Machbarkeits-Spike

Datum: 2026-12-21. Auftrag: WLAN-Verbindung zu SSID `mammutnet` über den On-Board-
ESP32-C6. Der ESP32-P4 hat **kein eigenes WLAN**; der C6 ist der Funk-Co-Prozessor.
Nutzer-Entscheid: erst Machbarkeits-Spike, C6 im Auslieferungszustand (Firmware unbekannt).

## Architektur (bestätigt)

**ESP-Hosted**: C6 = WLAN-/BT-Co-Prozessor, P4 = Host, Transport = **SDIO 3.0, 4-bit, 40 MHz**.
Quelle: Waveshare-Produktseite + Linux-Gizmos + Zephyr-Board-Definition.

**Zwei Varianten — FG ist für uns klar besser:**
- **ESP-Hosted-FG**: Der **C6 führt die komplette WLAN-/WPA2-Anmeldung selbst** aus. Linux
  bekommt ein einfaches Ethernet-artiges Netdev (`ethsta0`) + einen Steuerpfad (SSID/PW
  per Control-Kommando an den C6). **KEIN wpa_supplicant, KEIN mac80211/cfg80211 auf Linux.**
  → Unser bestehender DHCP-/IP-Stack (von der Ethernet-Arbeit) greift direkt. Teilprojekt
  „wpa_supplicant im NoMMU-Userland" entfällt damit weitgehend.
- **ESP-Hosted-NG**: 802.11-Management auf Linux (cfg80211) + wpa_supplicant nötig; laut
  Espressif-Changelog „not fully migrated". Für NoMMU deutlich schwerer. → NICHT nehmen.

## Hardware (autoritativ, Zephyr-Board-DTS `esp32p4_wifi6_dev_kit_esp32p4_hpcore.dts`)

C6-SDIO am **P4-Host, sdhc@1** (microSD = sdhc@0, geteilter Controller, serialisiert):
| Signal | P4-GPIO |
|---|---|
| CLK | 18 |
| CMD | 19 |
| D0 | 14 |
| D1 | 15 |
| D2 | 16 |
| D3 | 17 |
| C6-Reset/EN | **GPIO54** (active high) |

- 4-bit, max 40 MHz. **Keine Pin-Kollision** mit unserem Ethernet (28–35,49–52), USB
  (dedizierte Pads) oder microSD (39–45). microSD-Pins (43/44/39–42, GPIO45-Switch)
  stimmen exakt mit unserem Board → das Zephyr-Board ist dasselbe Design, Pins verwertbar.
- SDMMC-Controller @ 0x50083000 (unser dw_mmc treibt dort aktuell die microSD/slot). Der
  C6 nutzt dieselbe Controller-Instanz, aber die slot-1-Pins (14–19). Der defekte microSD-
  Slot stört nicht — wir fahren den C6-Slot unabhängig.
- Noch per Schaltplan gegenzuprüfen (Zephyr ist Board-Def, kein Schaltplan), aber microSD-
  Übereinstimmung macht es sehr wahrscheinlich korrekt.

## SCHALTPLAN-VERIFIZIERT (2026-12-22) — Pins ALLE korrekt

Offizieller Waveshare-Schaltplan (ESP32-P4-Module-datasheet.pdf, als PNG gerendert und
abgelesen). C6 = U12 (ESP32-C6FH8), P4 = U8 (ESP32-P4NRW32). **Netz-Labels direkt am C6-Die
abgelesen** — das ist autoritativ, nicht mehr nur Zephyr-Analogie:

| C6-Pin (U12) | C6-Funktion | **P4-GPIO (Netz)** | Pull |
|---|---|---|---|
| 25 | SDIO_DATA0 | **GPIO14** | 51K ↑ ESP_3V3 (R85) |
| 26 | SDIO_DATA1 | **GPIO15** | 51K ↑ (R84) |
| 27 | SDIO_DATA2 | **GPIO16** | 51K ↑ (R83) |
| 28 | SDIO_DATA3 | **GPIO17** | 51K ↑ (R82) |
| 24 | SDIO_CLK | **GPIO18** | 51K ↑ (R86) |
| 23 | SDIO_CMD | **GPIO19** | 51K ↑ (R87) |
| 4 | CHIP_PU (Enable) | **GPIO54** | 10K ↑ ESP_3V3 (R76) + 1µF RC (C116) |
| — | C6_IO2 | GPIO6 | — |

→ **Unser Shim stimmt exakt** (CLK18/CMD19/D0-3=14-17, Enable=GPIO54). Milestone-1-Stummheit
ist damit **kein Verdrahtungs-/Pin-Fehler.** CHIP_PU hat 10K-Pull-up → **C6 ist per Default
aktiviert**, unabhängig von GPIO54 (RC-Delay via C116). Enable-Problem ausgeschlossen.

**KORREKTUREN gegenüber früheren (falschen) Notizen in diesem Dokument:**
- **FALSCH war: „C6_IO9 = P4 GPIO30".** GPIO30 ist **EMAC RXD1** (bestätigt durch Buch
  + laufenden Ethernet). C6_IO9 ist der C6-eigene GPIO9, nur als **Modul-Pad 9** herausgeführt,
  NICHT mit einem P4-GPIO verbunden. → GPIO30 als Ausgang treiben hätte Ethernet (.92) zerstört.
  Der „GPIO30 HIGH treiben"-Plan ist damit **verworfen**.
- **FALSCH war: „C6_U0TXD/RXD → P4 GPIO34/35 (EMAC-Konflikt)".** Die C6-UART liegt auf
  **Modul-Pads 4 (C6_U0RXD) und 5 (C6_U0TXD)**, NICHT an P4-GPIOs → **kein EMAC-Konflikt.**
  Der C6-Boot-Log und das Flashen laufen über diese Pads (physischer Zugriff nötig).
- C6_IO9 (Download-Strap, Modul-Pad 9): Default HIGH (interner Pull-up) → C6 bootet normal aus
  Flash. Für Download-Modus muss Pad 9 beim Power-on auf LOW gezogen werden (externe Beschaltung).

## C6-Firmware
- Muss **esp-hosted-mcu 3.x** sein und zur Host-Treiber-Revision passen (sonst lädt der
  Treiber nicht — gleicher Git-Stand erforderlich).
- C6 ist „unberührt": vermutlich Waveshare-Werks-Hosted-FW, aber **Version unsicher** →
  wir müssen voraussichtlich esp-hosted-mcu-3.x-Slave-FW selbst bauen (ESP-IDF) und auf
  den C6 flashen. Flash-Weg auf diesem Board: C6 wird i. d. R. **durch den P4** geflasht
  (USB→P4→C6-UART-Passthrough) oder über dedizierte C6-UART (C6_U0TXD/RXD). **Physische
  Mithilfe des Nutzers wahrscheinlich nötig.** (Teilprojekt 1 — definiert, nicht umgangen.)

## Linux-Treiber (out-of-tree)
- Kommt aus `espressif/esp-hosted` (FG) bzw. `esp-hosted-mcu` Host-Teil; **nicht in
  Mainline 6.12**. Baut als Kernel-Modul `esp32_sdio.ko` (SDIO-Transport) + Hosted-Netdev.
- Port auf NoMMU-6.12 nötig: SDIO-Funktionssupport im MMC-Stack (CONFIG_MMC + SDIO),
  dw_mmc-Glue für slot-1-Pins, **nicht-kohärentes DMA** (unsere vorhandene Infra von EMAC/SD
  wiederverwenden), C6-Reset über GPIO54. Jemand hat `esp32_sdio.ko` bereits für einen C6
  gebaut (esp-hosted #638) — Präzedenz vorhanden.

## Verdikt
**Machbar, aber mehrere Sessions.** Die FG-Variante entschärft den größten NoMMU-Brocken
(kein wpa_supplicant/mac80211). Reststücke: (1) C6-Firmware bauen+flashen [physisch], (2)
SDIO-Host unter Linux (dw_mmc slot-1 + SDIO + DMA-Kohärenz), (3) Hosted-FG-Treiber-Port,
(4) Control-Kommando SSID/PW + DHCP (Stack vorhanden). Reihenfolge am besten: erst (2) als
eigenständiger Meilenstein (C6 über SDIO sehen, CMD5/IO_SEND_OP_COND-Antwort = Lebenszeichen),
das de-riskt vor dem Treiber-Port und sagt zugleich, ob die C6-Werks-FW überhaupt antwortet.

## Pin-Referenz (zum Gegenprüfen am Schaltplan, falls nötig)
C6-Slave-seitig (Standard esp-hosted): CLK=C6_GPIO19, CMD=18, D0–3=20–23, Reset=EN.

## Milestone 1 Ergebnis (2026-12-21): SDIO-Host läuft, C6 antwortet (noch) nicht

Umgesetzt (Shim `boot_shim.c`, Backup `.bak-preC6-*`): microSD-Host auf den C6-Slot
umgewidmet — Pins CLK18/CMD19/D0-3=14-17 (ESP-IDF SLOT_1, derselbe den Linux dw_mmc
scannt), C6-Reset über GPIO54, DT-Node `non-removable` + `cap-sdio-irq`. Shim+DTB gebaut
und geflasht (Kernel unangetastet).

**Ergebnis:** dw_mmc probt sauber (`DW MMC controller at irq 24`, `card is non-removable`,
Init-Versuche bei 400/300/200/100 kHz), aber:
```
mmc0: Failed to initialize a non-removable card
```
Der C6 antwortet auf **keiner** Reset-Polarität (GPIO54 getestet: enden-LOW *und* enden-HIGH)
auf irgendeine Karten-Init (SDIO CMD5, SD, MMC). Ethernet (eth0 .92) + USB laufen weiter —
**kein Regress** durch die Shim-Umwidmung.

**Interpretation:** Die SDIO-Host-Seite steht (gleiche Routing-Mechanik, die bei der microSD
bis ACMD41 kam). Das Schweigen des C6 bei beiden Polaritäten deutet stark auf den im Spike
markierten Unbekannten: **der C6 läuft keine Hosted-SDIO-Slave-Firmware** (Auslieferungszustand
≠ zwingend ESP-Hosted). → Nächster Schritt = **Teilprojekt 1: esp-hosted-mcu 3.x auf den C6
flashen** (physischer Flash-Weg nötig, i. d. R. durch den P4). Erst danach kann der C6 als
SDIO-Slave antworten.

Alternativ-Checks vor dem Flashen (falls gewünscht): C6-UART0-Boot-Log lesen (kollidiert mit
EMAC-TXD GPIO35 → Ethernet temporär opfern), oder GPIO54↔C6-Reset am Schaltplan gegenprüfen.

Shim-Stand: C6-Umwidmung aktiv geflasht; Revert via `boot_shim.c.bak-preC6-*` + Rebuild.

## C6-Flash-Weg + Firmware — Recherche (2026-12-21/22), für morgen vorbereitet

**Wichtiger neuer Verdacht (vor dem Flashen prüfen!):** Der C6 schweigt evtl. NICHT wegen
fehlender Firmware, sondern weil er in den **Download-Modus** bootet statt in die (vorhandene)
Werks-Firmware. Der C6-Strapping-Pin **C6_IO9** (= P4-**GPIO30**, aus Schaltplan) muss zum
Normal-Boot **HIGH** sein; liegt er beim Boot LOW, bleibt der C6 im Download-Modus → antwortet
nie auf SDIO. Unser Shim fasst GPIO30 nicht an — Default/Board-Pull entscheidet. **Morgen zuerst:
GPIO30 (C6_IO9) sicher HIGH treiben bzw. prüfen, dann erneut SDIO-Init.** Das könnte Milestone 1
ohne Flashen lösen (Waveshare: „C6 wird mit Werks-Firmware geliefert, i. d. R. nicht separat flashen").

**C6-Flash-Weg (Waveshare-FAQs, board-abhängig — unseren genau lesen):**
- Unser Board = **ESP32-P4-Module-DEV-KIT** → FAQ: https://docs.waveshare.com/ESP32-P4-Module-DEV-KIT/FAQ (morgen lesen).
- ESP32-P4-NANO-Muster: C6_IO9 beim Power-on LOW halten → C6-Download-Modus; P4 auch in Download-Modus; C6 über C6_U0RXD/U0TXD flashen.
- ESP32-P4-WIFI6-DEV-KIT-Muster: BOOT-Taste vor dem Einschalten halten → verhindert, dass der P4 den C6-Reset steuert; dann C6 normal flashen.
- Warnung: C6 hat Werks-Firmware; Quelle/Version/Recovery vorher sichern. (Bestätigt zugleich: C6_IO9=Download-Strapping.)
- C6 wird über **U0RXD/U0TXD** geflasht (nicht SDIO). Auf unserem Board: C6_U0TXD/RXD → P4 GPIO34/35 (= EMAC-TXD, Konflikt!) → Flash-Weg vermutlich über dedizierten Pfad/Jumper; FAQ klärt.

**Firmware-Build (esp-hosted-mcu Slave):**
- `idf.py create-project-from-example "espressif/esp_hosted:slave"`; `idf.py set-target esp32c6`;
  SDIO ist Default-Transport (menuconfig optional); `idf.py build`.
- C6-SDIO-Slave-Pins (fix): CMD=18, CLK=19, D0–D3=20–23, Reset=EN. (C6-seitig; passt zu unseren P4-Pins 18/19/14–17.)
- **Version:** Host-Treiber und C6-FW müssen gleiche Major-Version (3.x) haben. Unsere IDF = v5.4 →
  esp-hosted 3.x-Kompatibilität mit v5.4 morgen verifizieren (ggf. IDF-Version anpassen).

**Plan morgen (Reihenfolge):**
1. C6_IO9/GPIO30 HIGH erzwingen (Shim) → Reboot → SDIO-Init: antwortet der C6 jetzt? (billigster Test, evtl. löst es alles)
2. Falls nein: ESP32-P4-Module-DEV-KIT-FAQ lesen → exakten C6-Flash-Weg bestimmen.
3. esp-hosted-mcu 3.x Slave-FW für esp32c6 bauen (IDF-Version prüfen).
4. C6 flashen (physische Mithilfe Nutzer) → SDIO-Lebenszeichen.
5. Dann: Hosted-FG-Linux-Treiber-Port, Control (SSID mammutnet), DHCP.

Board-Stand jetzt: Shim mit C6-Umwidmung (SDIO-Host auf C6-Pins, GPIO54-Reset endet HIGH) geflasht,
Linux bootet sauber (eth0 .92, USB /dev/sda ok), `mmc0: Failed to initialize` (C6 stumm). Revert via
`loader/esp-idf-shim/main/boot_shim.c.bak-preC6-*`.

---

## UPDATE 2026-12-22 — C6-Firmware GEBAUT + Pins schaltplan-verifiziert

**1. C6-Firmware erfolgreich gebaut** (autonom):
- Quelle: `github.com/espressif/esp-hosted-mcu` v3.1.0, Beispiel `examples/wifi/sta/cp`
  (Coprocessor-FW, WiFi-Station, **SDIO**-Transport = Default; SPI nur fürs Espressif-EV-Board).
- Target esp32c6, gebaut auf **unserem IDF 5.4.3** (Manifest verlangt nominell >=5.5, aber der
  Code hat `#if ESP_IDF_VERSION < VAL(5,5,0)`-Guards → auf 5.4.3 lauffähig).
- Build-Kniffe: (a) Repo-Verzeichnis MUSS `esp_hosted` heißen (eh_checkout_check); (b) Git-
  Submodule nachziehen (`git submodule update --init --recursive`); (c) Manifest-Constraint
  `>=5.5`→`>=5.4.3` in allen `idf_component.yml`; (d) global `-Wno-error=format` in der Projekt-
  CMakeLists (32-Bit `size_t` vs `%lu` tripst IDFs `-Werror=format`).
- Artefakt: `eh_cp_wifi_sta.bin` = 1.056.864 B. Gesichert nach **`nommu-linux/c6-firmware/build/`**
  (+ bootloader/partition-table/ota_data). Flash-Skript: `nommu-linux/c6-firmware/flash-c6.sh`.
- Linux-Treiber-Quelle im selben Repo: `host/linux/eh_host_linux_kmod/driver/` (SDIO: `src/sdio/
  esp_sdio.c`). Baut mit `target=sdio ESP_SLAVE=CONFIG_TARGET_ESP32C6`.

**2. Kernel-Voraussetzung OK:** CONFIG_MMC=y mit voller SDIO-Funktionsschicht einkompiliert
(`sdio.o sdio_bus.o sdio_irq.o` …) → ein SDIO-Funktionstreiber KANN binden, SDIO-IRQ unterstützt.

**3. Treiber-Integration — Hürde:** `CONFIG_MODULES` ist **aus** → kein externes `.ko` möglich.
Der esp-hosted-Linux-Treiber muss **built-in** einkompiliert werden (wie EMAC/dwc2/dw_mmc).
ABER: Kernel-Image = 6.242.032 B in 6-MiB-Partition → nur ~48 KB frei. Der Treiber passt NICHT
ohne Partition-Wachstum (Kernel-Partition vergrößern, DTB@0x710000 + romfs@0x720000 verschieben,
Shim-Ladeadressen anpassen) ODER CONFIG_MODULES aktivieren (Image wächst ~30-50KB, NoMMU-insmod
unsicher). → Entscheidung erst, wenn der C6 nachweislich SDIO spricht (sonst Treiber für
unbestätigtes Ziel).

**4. Milestone-1-Stummheit — neuer Stand:** Pins + Enable sind schaltplan-korrekt (s.o.), C6 per
Pull-up aktiviert. Ursache liegt also auf **SDIO-Protokoll-/Firmware-Ebene**, nicht Hardware:
- Hypothese A: Werks-C6-FW ist nicht die erwartete SDIO-esp-hosted-Variante (andere Version/
  Transport) → mit unserer frisch gebauten FW flashen beseitigt die Unbekannte.
- Hypothese B: Shim macht SD-Memory-Init (CMD0/CMD8/ACMD41) am SDIO-only-C6 → evtl. Störung;
  Linux re-init sollte das aber aufheben (CMD0 GO_IDLE). Shim auf „nur Host+Enable, kein SD-Init"
  abspecken ist ein sicherer nächster Versuch.
- Hypothese C: C6 braucht länger zum Booten als die 400ms, oder Linux probt zu früh.

**5. Korrigierter Flash-Weg (physisch, Nutzer):** C6-UART = **Modul-Pads 4 (RXD)/5 (TXD)**,
Download-Strap = **Modul-Pad 9 (C6_IO9) beim Power-on LOW**, dazu P4 in Download-Modus. KEIN
EMAC-Konflikt (die alte GPIO34/35-Notiz war falsch). Skript `c6-firmware/flash-c6.sh <port>`.

**Nächste Schritte (korrigiert):**
1. (Nutzer-Entscheid) C6 mit unserer bekannten FW flashen (physisch, UART-Pads) ODER Werks-FW
   behalten und Shim auf „kein SD-Init" abspecken + C6-UART-Boot-Log lesen (physisch, Pad 5).
2. Sobald C6 auf SDIO antwortet (CMD5): esp-hosted-Linux-Treiber built-in integrieren
   (Partition-Wachstum nötig) → binden lassen.
3. Control-Pfad: SSID `mammutnet` / PW an C6 → Netdev `ethsta0` → DHCP.

## C6-UART-Stecker (P2) — EXAKTE Pinbelegung aus dem Schaltplan (2026-12-23)

Quelle: offizieller Waveshare-Schaltplan ESP32-P4-Module-DEV-KIT.pdf (Netzliste + Silkscreen).
Connector **P2** = "C6_UART", SH1.0 1,0mm 4-polig. **KEIN VCC/3V3-Pin** → Board per USB-C versorgen.

| P2-Pin | Silkscreen | Netz (Schaltplan)        | an USB-UART-Adapter |
|-------:|:-----------|:-------------------------|:--------------------|
| 1      | TXD        | C6_U0TXD (U2 Pin 5, C6 TX) | Adapter **RXD**     |
| 2      | RXD        | C6_U0RXD (U2 Pin 4, C6 RX) | Adapter **TXD**     |
| 3      | GNC (=GND) | GND                        | Adapter **GND**     |
| 4      | IO9        | C6_IO9 (U2 Pin 9, Strap)   | für Download → GND  |

Silkscreen-Reihenfolge am Stecker (oben→unten): IO9, GNC, RXD, TXD (= Pin4,3,2,1).

Download-Modus zum Flashen:
- **IO9 (P2.4) mit GND (P2.3) brücken** (Jumper), währenddessen Board einschalten/reseten.
- **P4 in Download-Modus**: BOOT-Taste (Key2) halten + RST (Key1) — Silkscreen "BOOT"/"RST" unten links.
- Nur 3 Signaldrähte nötig (Adapter TX→P2.2, RX→P2.1, GND→P2.3) + IO9↔GND-Brücke.

USB-C-Ports (Schaltplan): H1 = "USB TO UART" (CH343P, 1a86:55d3, = unsere Konsole/GPIO37/38),
H2 = "USB" (native P4-USB-Serial-JTAG, 303a:1001, + USB-Hub CH334). Zum C6-Flashen dient P2,
die USB-C nur zur Stromversorgung.

---

## NACHTRAG 2026-12-23 — ADAPTERLOSER C6-FLASH-WEG ENTDECKT (per P4 über USB-SDIO-OTA)

**Quelle:** Recherche zu Community-Projekt `pit711/espsoup-p4-bridge` (GPL-3, läuft auf
GENAU diesem Waveshare-Modul) + Waveshare-FAQ.

**Befund:** Der C6 lässt sich vom P4 aus **über SDIO per OTA** neu flashen — ganz OHNE
externen UART-Adapter, nur über den USB-C-Port "USB" (H2, native P4-USB-JTAG). Mechanismus
im Bridge-Firmware (`main/main.c`), MODE_HOSTED-Zweig:
```
esp_hosted_slave_ota_begin();
esp_hosted_slave_ota_write(chunk, n);   // Stream der App-Bytes
esp_hosted_slave_ota_end();
esp_hosted_slave_ota_activate();
```
Host-Tool `tools/flash.py --only-c6 --c6 <datei.bin>` schickt eine BELIEBIGE C6-App-Datei
(Rohbytes + CRC32) über den Serial-Bridge-Pfad `P4 OTA <len> <crc>` an den P4, der sie per
esp_hosted-OTA an den C6 weiterreicht.

**WICHTIGE GRENZEN (ehrlich):**
1. OTA schreibt NUR das **App-Image** in einen OTA-Slot des C6 — NICHT Bootloader (0x0),
   NICHT Partitionstabelle (0x8000), NICHT otadata (0xd000). Für uns OK, solange der
   Werks-C6 bereits einen gültigen esp_hosted-Bootloader+Parttable hat (hat er — er bootet
   ESP-Hosted). Unser `eh_cp_wifi_sta.bin` IST ein reines App-Image → passt.
2. **UNBEWIESEN:** espsoup behauptet, Werks-ESP-Hosted-C6 nehme den OTA-Pfad an. Mein
   RPC-ECHO-TEST zeigte aber, dass die Werks-FW rel-3-RPC nur ECHOT. Ob die (ältere)
   esp_hosted-v0.0.25-Werks-FW den `esp_hosted_slave_ota_*`-Pfad (esp_hosted ^2) versteht,
   ist offen und am Board zu testen.
3. **DESTRUKTIV ZUM TESTEN:** espsoup-Bridge-FW zu flashen überschreibt den P4 komplett
   (Bootloader@0x2000, Parttable@0x8000, otadata@0xf000, App@0x20000) → unser Linux-Boot
   geht dabei weg. REVERSIBEL (wir haben alle Images via build-all.sh), aber ein echter
   Umweg. Besser: unseren EIGENEN boot_shim um einen optionalen esp_hosted_slave_ota-Pfad
   erweitern (kein Linux-Verlust) — Aufwand/IDF-Kompatibilität (esp_hosted ^2 braucht
   IDF >=5.3; Shim ist 5.4.3; SDMMC-Ownership-Konflikt mit unserer manuellen Init) noch
   zu klären.
4. espsoup braucht ESP-IDF 6.2 (Target esp32p4); Komponenten esp_wifi_remote, esp_hosted ^2,
   esp_serial_slave_link ^1.1.

**ZWEI WEGE ZUM C6-FLASH — Entscheidung des Nutzers:**
- **Weg A (adapterlos, per P4/USB-OTA):** kein Kauf nötig; aber unbewiesen (Werks-FW-OTA?),
  und zum Testen entweder destruktiver espsoup-Bridge-Flash (reversibel) oder Shim-Umbau.
- **Weg B (UART-Adapter, ROM-Download):** erprobter Standardpfad (Waveshare-FAQ: IO9 low +
  C6_U0RXD/TXD); flasht Bootloader+Parttable+App sauber neu; braucht 3,3-V-USB-UART-Adapter
  + SH1.0-4P-Kabel an P2. Beweis-sicher, aber Kauf + Warten.
