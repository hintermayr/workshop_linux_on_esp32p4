# microSD-Bringup unter NoMMU-Linux — Analyse & Plan (2026-12-23)

Vorbereitung auf Nutzerwunsch, während WiFi-C6 (auf Flash-Adapter) pausiert.

## Kernbefund: microSD und C6 teilen EINEN Controller

- Der ESP32-P4 hat **einen** SDMMC-Host (DW-MSHC @ `0x50083000`) mit 2 Slots.
- **Mainline `dw_mmc` ist Single-Slot** (`host->slot` = ein Zeiger; die alte
  Multi-Slot-Array-Unterstützung ist seit ~2015 aus dem Kernel entfernt).
- Aktuell ist dieser eine Slot im DT (`dts/esp32p4-boot.dts`, `mmc@50083000`,
  `non-removable`, `cap-sdio-irq`) + im Shim auf den **C6** konfiguriert
  (Pins CLK18/CMD19/D0-3=14-17, Reset GPIO54).

**Konsequenz:** microSD und C6-WiFi können auf Linux **nicht gleichzeitig** laufen,
solange `dw_mmc` nur einen Slot fährt. Möglich sind:
- **(A) Umschaltbar** (Build-/Boot-Zeit: entweder C6-WiFi ODER microSD) — einfach, empfohlen.
- **(B) Echte Koexistenz** — braucht Multi-Slot-`dw_mmc` (großer Treiber-Umbau) oder
  Laufzeit-Ummappen (hässlich; C6 ist ein dauer-aktives Netdev → kaum praktikabel).

Die „microSD ist hardware-dead"-Annahme im Shim-Kommentar war **nie verifiziert**
(Feasibility-Doku Z.40). **Schaltplan-Check (heute): der Slot SD1 (TF-07F) ist voll
bestückt und verdrahtet** → der Slot ist nutzbar.

## microSD-Hardware (aus dem offiziellen Schaltplan)

Socket **SD1** (TF-07F), 4-Bit-SD. P4-GPIOs:

| SD-Signal | P4-GPIO | SD1-Pin |
|:----------|:-------:|:-------:|
| CLK       | GPIO43  | 5       |
| CMD       | GPIO44  | 3       |
| D0        | GPIO39  | 7       |
| D1        | GPIO40  | 8       |
| D2        | GPIO41  | 1       |
| D3        | GPIO42  | 2 (CD/D3) |
| VDD-Switch| GPIO45  | 4 (über Q1 AO3401, P-MOSFET) |
| Card-Detect | (SD1-Pin 9, GPIO noch zu verifizieren) | 9 |
| GND       | —       | 6, 10   |

**Power-Pfad (wichtig!):** SD1_VDD kommt NICHT vom Haupt-3V3, sondern vom
**internen P4-LDO VO4** (`VFB_VO4`, U2-Pin 66) → R80(0R) → Q1 (P-FET, Gate=GPIO45)
→ SD1_VDD. Also sind BEIDE nötig: (1) **LDO VO4 @3,3 V aktivieren**
(`esp_ldo_acquire_channel({.chan_id=4,.voltage_mv=3300})`), (2) GPIO45-Switch an
(LOW=on, P-FET). Ohne VO4 bekommt die Karte keinen Strom. (Der C6 läuft am
Haupt-ESP_3V3 → braucht weder VO4 noch GPIO45.)

Polarität GPIO45 und CD noch am HW festzuklopfen (VO4+GPIO45 sind im Shim umgesetzt).

## UMSETZUNGSSTAND (2026-12-23) — Variante A implementiert & Compile-verifiziert

Board-unabhängig umgesetzt (Test am Board steht noch aus):
- **Shim** `loader/esp-idf-shim/main/boot_shim.c`: Build-Flag `SHIM_TARGET_SD`
  (Default 0 = C6, unverändert). SD-Branch = Pins 43/44/39-42 + **LDO VO4 @3,3 V**
  (`esp_ldo_acquire_channel`) + VDD-Switch GPIO45 (LOW=on) statt C6-Pins + GPIO54-Reset.
  Beide Branches **kompilieren UND linken** (idf.py build RC=0, mit/ohne
  `-DSHIM_TARGET_SD=1`; VO4-Code nur im SD-Image, Default-Image wieder reiner C6-Log).
  REQUIRES um `esp_hw_support` ergänzt (LDO-API).
- **CMake** `main/CMakeLists.txt`: `-DSHIM_TARGET_SD=1` → Compiler-Define (verifiziert aktiv).
- **DT** `dts/esp32p4-boot-sd.dts`: Kopie von `-boot.dts`, nur `mmc@50083000` geändert
  (`cap-sdio-irq`+`non-removable` raus, `disable-wp` rein, `broken-cd` bleibt).
  **dtc-kompiliert** sauber.
- **Build/Flash** `build-all.sh` + `flash-all.sh`: Env-Var `SD_BUILD=1` wählt SD-DTS +
  Shim-Flag (Default unverändert). Syntaxgeprüft.

**So baut/flasht man die SD-Variante** (wenn Board + Zeit da):
```sh
SD_BUILD=1 ./build-all.sh
SD_BUILD=1 ./flash-all.sh /dev/ttyACM0
```
Dann ist C6-WiFi in diesem Image inaktiv und der eine Slot bedient die microSD.

**Noch am Board zu verifizieren:** GPIO45-Power-Polarität (sonst `SHIM_SD_PWR_ON_LEVEL`
flippen) und ob der Übergabe-/Routing-Mechanismus mit den microSD-Pins genauso greift
wie beim C6.

## Was zu tun ist (umschaltbare Variante A)

Die Routing-/Clock-/DMA-Mechanik ist identisch zum C6-Weg (gleiche `route_sdio`-/
HP_SYS-Clock-/non-coherent-DMA-Infrastruktur) — nur andere Pins + Power statt Reset.

1. **Shim `loader/esp-idf-shim/main/boot_shim.c`:**
   - SD-Pin-Defines auf die microSD-Pins umstellbar machen:
     `CLK=43 CMD=44 D0=39 D1=40 D2=41 D3=42` (statt 18/19/14-17).
   - Statt C6-Reset (GPIO54) den **Power-Switch GPIO45** aktivieren (VDD an).
   - Slot: dieselbe Slot-Mechanik; Übergabe-Clock niedrig lassen (Linux reprogrammiert).
   - Am besten **per Build-Flag** (`SHIM_TARGET_SD` vs `SHIM_TARGET_C6`), damit beide
     Konfigs koexistieren und man per Rebuild umschaltet.
2. **Device-Tree `dts/esp32p4-boot.dts` (`mmc@50083000`):**
   - `non-removable` **entfernen**; stattdessen `cd-gpios` (falls CD-GPIO verifiziert)
     oder `broken-cd`/`disable-wp`.
   - `bus-width = <4>;` setzen.
   - `cap-sdio-irq` **entfernen** (ist SD-Karte, keine SDIO-Funktion).
   - optional `vmmc-supply` als fixed-regulator über GPIO45.
   - Als eigener DT-Zweig/Overlay für den SD-Build (parallel zum C6-DT).
3. **Kernel-Config: VERIFIZIERT bereits SD-fähig** (keine Änderung für FAT32 nötig):
   `CONFIG_MMC=y`, `CONFIG_MMC_BLOCK=y`, `CONFIG_MMC_DW=y`, `CONFIG_MMC_DW_PLTFM=y`,
   `CONFIG_FAT_FS=y`, `CONFIG_VFAT_FS=y`, `CONFIG_NLS_CODEPAGE_437=y`,
   `CONFIG_NLS_ISO8859_1=y`, `CONFIG_BLOCK=y`.
   **ERLEDIGT 2026-12-23:** `CONFIG_EXFAT_FS=y` + `CONFIG_NLS_UTF8=y` aktiviert
   (für SDXC-Karten >32 GB, die meist exFAT nutzen). Kernel baut sauber mit
   `fs/exfat/*.o`, Image +49 KB. In `.config` (Build-Quelle) + getracktem
   `kernel/rv32_nommu_6.12.config` eingetragen.
   `CONFIG_REGULATOR_FIXED_VOLTAGE` NICHT gesetzt → GPIO45-Power besser direkt im
   Shim schalten (wie GPIO54 beim C6), kein DT-`vmmc-supply`/Regulator-Node nötig.

## Erster Test-Meilenstein (wenn Board + Zeit da)

SD-Build flashen (C6/WiFi dabei inaktiv), Karte einstecken, erwartet:
`mmc0: new SD card`, `mmcblk0`, `mmcblk0p1` → mounten, lesen/schreiben.
Das verifiziert microSD-HW + dw_mmc-SD-Pfad unabhängig vom C6.

## Offene Entscheidung für den Nutzer

Soll SD **(A) umschaltbar** mit WiFi sein (empfohlen, einfach) oder ist **(B) echte
Koexistenz** nötig? (B) würde erheblichen `dw_mmc`-Multi-Slot-Aufwand bedeuten.
Bis dahin ist der sinnvolle, testbare Schritt die umschaltbare Variante A.
