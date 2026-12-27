# Dual-Board: NoMMU-Linux auf Guition JC1060P470C **und** Waveshare ESP32-P4-WIFI6-Touch-LCD-7B

Stand 2026-12-27. Ziel (Nutzer): „das Linux soll auf beiden Boards laufen."
Ergebnis dieser Sitzung: **ein Kernel-Image für beide Boards**, die Board-Wahl
steckt allein im kleinen DTB (DSI-Knoten-`compatible`). Guition ist getestet und
unverändert; der Waveshare-Pfad ist implementiert und baut, **aber am Glas noch
nicht validiert** (braucht einen Kaltstart auf dem Waveshare-Board).

## Warum das klein ist: die Boards sind fast identisch

Aus dem offiziellen Waveshare-BSP (`waveshare__esp32_p4_wifi6_touch_lcd_7b`
3.0.1), der Zephyr-Board-Definition und dem Demo-sdkconfig extrahiert. **Gleich**
auf beiden Boards (also kein Code-Unterschied nötig):

- **C6-WLAN über SDIO**: CLK=18, CMD=19, D0-3=14/15/16/17, C6-Reset=54 aktiv-high.
  → `S12wifi` + esp_hosted-Treiber unverändert.
- **Touch GT911**: I2C SCL=8, SDA=7, Adressen 0x5D/0x14, RST/INT **nicht** am P4
  (NC). → `esp32p4-gt911`-Bitbang-Treiber unverändert.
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

## Offen: Hardware-Validierung (Waveshare)

Der Waveshare-Pfad ist nicht am Panel bewiesen. Nötig, wenn das Waveshare-Board
angesteckt ist (DSI-PLL rastet nur bei echtem Kaltstart):

1. `./flash-all.sh --kernel-only --board waveshare7b`, dann Board kalt starten.
2. Erwartung im Log: „board: EK79007 …", „PHY PLL locked" (Status mit Bit0=1),
   „panel init sequence sent (9 commands)", „scanout underrun_raw=0", fbcon
   „switching to colour frame buffer device 128x37".
3. Am Glas: Login-Prompt sichtbar, Touch tippt. Falls Bild verschoben →
   VID-HLINE/HSA/HBP nachziehen (dieselbe Klasse Bug wie der 512-px-Versatz auf
   dem Guition, siehe Buch/Memory). Falls schwarz trotz PLL-Lock → EK79007-Init
   (LP-Modus steht schon global) bzw. Backlight-GPIO 32 prüfen.

Touch und WLAN sollten ohne Änderung laufen (identische Pins). Falls der
Waveshare-Touch doch anders reagiert: GT911 ist derselbe Chip, gleiche Adressen.
