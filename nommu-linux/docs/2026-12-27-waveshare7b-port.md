# Dual-Board: NoMMU-Linux auf Guition JC1060P470C **und** Waveshare ESP32-P4-WIFI6-Touch-LCD-7B

Stand 2026-12-27. Ziel (Nutzer): „das Linux soll auf beiden Boards laufen."
Ergebnis: **ein Kernel-Image für beide Boards**, die Board-Wahl steckt allein im
kleinen DTB (DSI-Knoten-`compatible`). Guition ist getestet und unverändert; der
Waveshare-Pfad ist **am Glas validiert** — Display (Login + osk, ohne Flackern)
**und** Touch (GT911, osk per Finger bedienbar) auf dem echten 7B-Board bestätigt
(2026-12-27). Der letzte Blocker war der Touch-Reset auf **GPIO23** (siehe unten).

## Warum das klein ist: die Boards sind fast identisch

Aus dem offiziellen Waveshare-BSP (`waveshare__esp32_p4_wifi6_touch_lcd_7b`
3.0.1), der Zephyr-Board-Definition und dem Demo-sdkconfig extrahiert. **Gleich**
auf beiden Boards (also kein Code-Unterschied nötig):

- **C6-WLAN über SDIO**: CLK=18, CMD=19, D0-3=14/15/16/17, C6-Reset=54 aktiv-high.
  → `S12wifi` + esp_hosted-Treiber unverändert.
- **Touch GT911**: I2C SCL=8, SDA=7, Adressen 0x5D/0x14 — identisch. **Aber der
  Touch-Reset unterscheidet sich** (das BSP labelt ihn irreführend als NC, siehe
  „Touch-Reset" unten): Guition fährt ohne getriebenen Reset, der Waveshare
  braucht einen aktiv getriebenen Reset-Puls auf **GPIO23**.
- **DSI-PHY-LDO**: Kanal 3, 2500 mV. → unverändert.
- **Chip** ESP32-P4 Rev v1.3, 32 MB PSRAM, 32 MB Flash.

**Unterschiedlich** sind nur die Display-Parameter:

| Parameter | Guition JC1060P470C | Waveshare 7B |
|---|---|---|
| Panel-Chip | JD9165 | **EK79007** |
| DSI-Lane-Rate | 750 Mbps | **1000 Mbps** |
| PHY-PLL (20 MHz Ref) | N=2, M=75 | **N=2, M=100** |
| `hs_freq_sel` | 0x19 | **0x2A** (Bereich [1000,1050) aus `soc_mipi_dsi_phy_pll_ranges`) |
| H-Porches (pw/bp/fp) | 20/160/160 (htotal 1399*) | **10/160/160 (htotal 1354)** |
| V-Porches (pw/bp/fp) | 10/23/12 | **1/23/12** |
| LCD-Reset-GPIO | 27 | **33** |
| Backlight-GPIO | 23 | **32** |

\* Guition nutzt historisch ein leicht gefudgtes hfp; die Zahlen sind im Treiber
als getestete Konstanten hinterlegt.

### DPI-Takt bleibt gleich → VID-Timing neu gerechnet

Beide Boards fahren den DPI-Scanout mit **PLL_F160M/7 = 22,857 MHz** (≈25 Hz),
weil die PSRAM-Bandbreite der Flaschenhals ist (der Kernel liegt selbst im
PSRAM). Die DSI-VID-Timings stehen in Lane-Byte-Clock-Einheiten:
`Wert = Pixel * ratio`, `ratio = lane_rate / dpi_clk / 8`.

- Guition: 750 / 22,857 / 8 = **4,1016** → HSA=82, HBP=656, HLINE=5738.
- Waveshare: 1000 / 22,857 / 8 = **5,4688** → HSA=round(10·5,4688)=**55**,
  HBP=round(160·5,4688)=**875**, HLINE=round(1354·5,4688)=**7405**.
  V-Timing (in Zeilen, taktunabhängig): VSA=1, VBP=23, VFP=12.

### EK79007-Init-Sequenz (aus `esp_lcd_ek79007.c`, vendor default)

Nur 8 Register + SLPOUT + DISPON (die SLPOUT/DISPON ohne Parameter → DCS Short
Write, `dsi_cmd_write` mit n=0):

```
0x80=0x8B 0x81=0x78 0x82=0x84 0x83=0x88 0x84=0xA8 0x85=0xE3 0x86=0x88
0x11 (SLPOUT, 120 ms) 0x29 (DISPON, 50 ms)
```

## Was implementiert wurde

- `drivers/video/fbdev/esp32p4-dsi.c`: `struct board_cfg` mit beiden Boards
  (`board_guition`, `board_waveshare7b`), gewählt in `probe()` per
  `of_device_is_compatible(..., "esp,esp32p4-dsi-ek79007")`. Alle
  boardspezifischen Werte (Panel-Init-Tabelle, PLL M/N, `hs_freq_sel`,
  VID-Timing, Reset-/Backlight-GPIO) kommen aus `d->bc->…`. Zweiter
  `of_match`-Eintrag. **Guition-Werte 1:1 die bisherigen → Verhalten des
  getesteten Boards unverändert** (Default, wenn der alte DTB genutzt wird).
  EK79007-Init-Tabelle ergänzt. Baut warnungsfrei.
- `dts/esp32p4-waveshare7b.dts` (+ `.dtb`): identisch zur Guition-DTS bis auf
  das DSI-`compatible`; reproduzierbar via `tools/make-waveshare-dts.sh`.
- `build-all.sh`: baut zusätzlich die Waveshare-DTB.
- `flash-all.sh`: neuer Schalter `--board guition|waveshare7b` (wählt den DTB;
  dasselbe Image). Beispiel: `./flash-all.sh --kernel-only --board waveshare7b`.

## Touch-Reset: GPIO23 (der entscheidende Waveshare-Fund)

Das Display lief sofort nach den DSI-Fixes, **der Touch zunächst nicht**: Der
GT911 meldete sich zwar auf I2C (0x5D, Produkt-ID „911", 1024×600), lieferte aber
**0 Kontakte**. Ursache aus dem **echten Board-Schaltplan** (`files.waveshare.com/
wiki/ESP32-P4-WIFI6-Touch-LCD-7B/…pdf`, Netze per `pdftotext -bbox` + gerenderten
Ausschnitten verfolgt):

| Netz | P4-Pin | Hinweis |
|---|---|---|
| ESP_I2C_SDA / SCL | GPIO7 / GPIO8 | gemeinsamer I2C-Bus |
| BL_CTRL (Backlight) | GPIO32 | über 0R R48 |
| RESET_LCD | GPIO33 | über 0R R42 |
| **RESET_TP (Touch-Reset)** | **GPIO23** | über 0R R54 |
| **INT_TP** | **(kein P4-Pin)** | nur Pull R65/C73 → Adresse latcht 0x5D |

Das BSP (`BSP_LCD_TOUCH_RST = GPIO_NUM_NC`) ist also **falsch** — der Touch-Reset
hängt physisch an **GPIO23**. Weil unser Treiber GPIO23 nie trieb, blieb der
GT911 (nahe) im Reset: per I2C lebendig, aber Scan-Engine aus. (GPIO21/22 sind
auf diesem Board **CAN**, kein Touch.)

**Fix in `drivers/input/touchscreen/esp32p4-gt911.c`** (board-gated per
`of_machine_is_compatible("waveshare,esp32p4-wifi6-touch-lcd-7b")`, Guition
unangetastet):
- `gt911_hw_reset()`: aktiv-low Reset-Puls auf GPIO23 (low 12 ms → high → 120 ms
  Firmware-Boot). INT bleibt unberührt (fester Board-Pull → 0x5D).
- `gt911_poll()`: X/Y **gespiegelt** (`x_max-x`, `y_max-y`) — das BSP setzt
  `mirror_x=1, mirror_y=1`, sonst landen osk-Tasten an der falschen Stelle.

## Hardware-Validierung (Waveshare) — ERLEDIGT (2026-12-27)

Auf dem angesteckten Waveshare-7B kalt gestartet, Nutzer bestätigt:
- **Display**: „es kommt der Login und das osk, dauerhaft ohne Flackern."
- **Touch**: „kalt gestartet, Touch geht" — osk-Tasten tippen am Login-Prompt.

Reproduzieren (DSI-PLL rastet nur bei echtem Kaltstart, USB ab/an):
1. `./flash-all.sh --kernel-only --board waveshare7b`, dann Board **kalt** starten.
2. Log-Erwartung: „board: EK79007 …", „PHY PLL locked" (Bit0=1), „panel init
   sequence sent (9 commands)", „post-video DISPON sent", „scanout
   underrun_raw=0", fbcon „switching to colour frame buffer device 128x37",
   GT911 „product_id … ('911') … addr=0x5d" + „detected: 1024x600 touch area".
3. Am Glas: Login + osk sichtbar, Touch tippt. Hinweise, falls etwas abweicht:
   Bild verschoben → VID-HLINE/HSA/HBP nachziehen; schwarz trotz PLL-Lock →
   EK79007-Init bzw. Backlight-GPIO 32; Touch „0 Kontakte" → GPIO23-Reset-Puls
   bzw. `is_ws`-Erkennung prüfen.

WLAN (C6/SDIO) läuft unverändert (identische Pins).
