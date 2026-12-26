# ESP32-P4 MIPI-DSI → Linux fbdev: Portierungsplan (2026-12-26)

Ziel: Linux-Konsole (fbcon) auf dem **JD9165**-Panel (1024×600, MIPI-DSI) des
Guition JC1060P470C_I_W_Y. Architektur (vom Nutzer gewählt): **alles in Linux**, eigener
Plattform-fbdev-Treiber (kein DRM/KMS, kein Shim-Weg). Muster wie EMAC/SDIO: mainline-nahe
Struktur + P4-Glue per Direkt-Register, FB in Linux-eigenem reserved-memory.

Der ESP32-P4-DSI-Host ist **Synopsys DesignWare MIPI-DSI**. Die hier dokumentierte Sequenz
ist 1:1 aus dem auf GENAU diesem Board bewiesenen ESP-IDF v5.5 extrahiert:
`components/hal/mipi_dsi_hal.c`, `components/esp_lcd/dsi/esp_lcd_mipi_dsi_bus.c`,
`.../esp_lcd_panel_dpi.c`, `.../esp_lcd_panel_io_dbi.c`,
`components/hal/esp32p4/include/hal/mipi_dsi_{host,phy,brg}_ll.h`,
`components/hal/esp32p4/include/hal/mipi_dsi_ll.h` (PCR/Takt),
`components/esp_hw_support/ldo/esp_ldo_regulator.c` (PHY-Power).

## Board-Parameter (hart belegt)
- Panel JD9165, 1024×600, RGB565 (16 bpp). Reset=GPIO27, Backlight=GPIO23 (active-high).
- DSI: **2 Data-Lanes, lane_bit_rate = 750 Mbps.**
- DPI: dpi_clock 52 MHz; hsync pw=20 bp=160 fp=160; vsync pw=10 bp=23 fp=12.
- DSI-PHY-Versorgung: interner **LDO-Kanal 3 @ 2500 mV** (esp_ldo_acquire_channel).
- Framebuffer: 1024*600*2 = 1.228.800 B. Platz: PSRAM-Rest **0x49C00000–0x4A000000**
  (4 MiB, NICHT an Linux vergeben — Linux-RAM = 0x48200000+26 MiB endet 0x49C00000).

## Bring-up-Sequenz (geordnet, aus esp_lcd_new_dsi_bus + mipi_dsi_hal_init)
1. **LDO-Kanal 3 @ 2500 mV** an (DSI-PHY-Analogversorgung). [esp_ldo_regulator.c — Registerweg
   noch zu extrahieren; evtl. im Shim wie SD-VO4, oder Linux-Direktregister.]
2. **APB-Bus-Takt** für DSI-Host+Bridge an + Register-Reset (`mipi_dsi_ll_enable_bus_clock`,
   `mipi_dsi_ll_reset_register`) → PCR-Register.
3. **PHY-Taktquellen** an: PLL-Ref-Clock-Source + Config-Clock-Source (esp_clk_tree). Auf P4
   rev<v3: `MIPI_DSI_PHY_PLLREF_CLK_SRC_DEFAULT_LEGACY`. Dann `set_phy_config_clock_source`,
   `enable_phy_config_clock`, `set_phy_pllref_clock_source`, `set_phy_pll_ref_clock_div(1)`,
   `enable_phy_pllref_clock`.
4. **mipi_dsi_hal_init**: `phy_ll_set_data_lane_number(2)`; `host_ll_power_on_off(true)`;
   `phy_ll_power_on_off(true)`; `phy_ll_reset`; `phy_ll_enable_clock_lane(true)`;
   `phy_ll_force_pll(true)`; `brg_ll_reset`.
5. **PHY-PLL** (mipi_dsi_hal_configure_phy_pll): f_vco = M/N·f_ref, M gerade, 5–40 MHz pro N.
   hs_freq_sel aus soc_mipi_dsi_phy_pll_ranges[lane_bit_rate]. PHY-Register (über
   test-interface, mipi_dsi_hal_phy_write_register): `0x44 = hs_freq_sel<<1`; `0x19 = 0x30`;
   `0x17 = N-1`; `0x18 = (M-1)&0x1F`; `0x18 = 0x80 | ((M-1)>>5)&0x0F`. PHY-Reg-Schreibweg:
   write_clock(0), write_reg_addr(a), clock-Puls(1→0), write_reg_val(v), clock-Puls(1→0).
6. **Warten**: `phy_ll_is_pll_locked`, dann `phy_ll_are_lanes_stopped(2)`.
7. **Host-Grundkonfig**: `host_ll_enable_video_mode(false)` (command mode);
   `host_ll_set_clock_lane_state(AUTO|HS)`; `phy_ll_set_switch_time(50,104,46,128)`;
   `host_ll_enable_rx_crc/ecc(true)`; `host_ll_enable_tx_eotp(true,false)`;
   `host_ll_set_timeout_clock_division(round(mbps/8/10))`;
   `host_ll_set_escape_clock_division(round(mbps/8/18))` (TX-Escape 18 MHz);
   `host_ll_set_timeout_count(0×7)`; `phy_ll_set_max_read_time(6000)`;
   `phy_ll_set_stop_wait_time(0x3F)`.
8. **Panel-Init (JD9165 DCS, command mode)**: GPIO27-Reset-Puls (hi/5ms, lo/10ms, hi/120ms —
   JD9165 reset_active). Dann Tabelle `vendor_specific_init_default[]` (aus
   esp_lcd_jd9165.c, ~60 DCS-Kommandos, 0x30-Page-Switches + Gamma/Power) per DCS-Write
   (mipi_dsi_hal_host_gen_write_dcs_command: short-write-0/1 für ≤2 B Payload, long-write
   sonst). Abschluss 0x11 (SLPOUT, 120 ms), 0x29 (DISPON, 50 ms).
9. **DPI/Scanout (esp_lcd_panel_dpi.c, noch zu extrahieren)**: DPI-Color-Coding RGB565,
   BRG-Timing (mipi_dsi_brg_ll_set_horizontal/vertical_timing mit hsw/hbp/act/hfp bzw.
   vsw/vbp/act/vfp), DPI-Clock-Divider (clk_src/52MHz), Framebuffer-DMA-Adresse in der BRG
   auf unsere feste FB-Adresse (0x49C00000) setzen, kontinuierlicher Refresh, dann
   `host_ll_enable_video_mode(true)` + `brg_ll_enable(true)`.
10. **Backlight GPIO23 = 1** (an, nach Panel-Init).

## Linux-Integration
- **Kernel-Config**: `CONFIG_FB=y`, `CONFIG_FB_SYS_FOPS`/`CONFIG_FB_SYSMEM_HELPERS` (RAM-FB),
  `CONFIG_FRAMEBUFFER_CONSOLE=y`, `CONFIG_FRAMEBUFFER_CONSOLE_DETECT_PRIMARY=y`. evdev/uinput
  sind schon an.
- **fbdev**: eigenes `fb_info` mit 1024×600 RGB565, `smem_start=0x49C00000`,
  `fb_ops` = sysmem-Helfer (fb_sys_read/write, deferred-IO optional). `register_framebuffer`
  → /dev/fb0 → fbcon bindet automatisch (Ziel 1).
- **Cache-Kohärenz (NoMMU, kritisch, wie ch27/esp32p4-dma.c)**: FB liegt in PSRAM (cached,
  non-coherent). Die BRG-DMA liest ihn. Entweder FB-Region non-cached mappen ODER per
  deferred-IO nach jedem Schreib-Fenster `riscv_nonstd_cache_ops.wback(fb, size)`. Für fbcon
  (viele kleine Schreibzugriffe) ist deferred-IO + periodischer wback der pragmatische Weg.
- **DTS**: reserved-memory-Node für den FB (no-map, 0x49C00000/0x12C000) + Plattform-Node
  `compatible="esp,esp32p4-dsi"` mit den Timings/Pins/lane-rate als Properties.

## Register-Blöcke — AUFGELÖSTE Basisadressen (hw_ver1 reg_base.h, 2026-12-26)
- **DSI-Host (DW-MIPI-DSI)** = `DR_REG_HPPERIPH0_BASE(0x50000000) + 0xA0000` = **`0x500A0000`**.
  Register sind Standard-DW-MIPI-DSI (PWR_UP@0x04, CLKMGR_CFG@0x08, DPI_VCID@0x0c,
  DPI_COLOR_CODING@0x10, DPI_CFG_POL@0x14, DPI_LP_CMD_TIM@0x18, PCKHDL_CFG@0x2c,
  GEN_VCID@0x30, MODE_CFG@0x34, VID_MODE_CFG@0x38, VID_PKT_SIZE@0x3c, VID_NUM_CHUNKS@0x40,
  VID_NULL_SIZE@0x44, VID_HSA_TIME@0x48, VID_HBP_TIME@0x4c, VID_HLINE_TIME@0x50,
  VID_VSA_LINES@0x54, VID_VBP_LINES@0x58, VID_VFP_LINES@0x5c, VID_VACTIVE_LINES@0x60,
  GEN_HDR@0x6c, GEN_PLD_DATA@0x70, CMD_PKT_STATUS@0x74, PHY_TMR_LPCLK_CFG@0x98,
  PHY_TMR_CFG@0x9c, PHY_RSTZ@0xa0, PHY_IF_CFG@0xa4, PHY_TST_CTRL0@0xb4, PHY_TST_CTRL1@0xb8,
  PHY_STATUS@0xb0, INT_ST0@0xbc …). **Offsets gegen mainline `drivers/gpu/drm/bridge/synopsys/dw-mipi-dsi.c` gegenprüfen** (zuverlässigste Quelle, identische Karte).
- **DSI-Bridge (BRG, Espressif-eigen)** = `0x50000000 + 0xA0800` = **`0x500A0800`**.
- **BRG-MEM-FIFO (DW-GDMA-Ziel, fixed addr)** = **`0x50105000`** (`MIPI_DSI_BRG_MEM_BASE`).
- **HP_SYS_CLKRST** = `DR_REG_HPPERIPH1_BASE(0x500C0000) + 0x26000` = **`0x500E6000`**.

### HP_SYS_CLKRST — benötigte Felder (flache _reg.h-Offsets, als writel-RMW)
- `SOC_CLK_CTRL1` `+0x18`: `reg_dsi_sys_clk_en` = **BIT(12)**  → DSI-Bus-Takt an.
- `HP_RST_EN0`   `+0xc0`: `reg_rst_en_dsi_brg` = **BIT(26)** → 1 dann 0 (Reset-Puls).
- `PERI_CLK_CTRL02` `+0x38`: `reg_mipi_dsi_dphy_clk_src_sel` = **[31:30]**
  (0=PLL_F20M, 1=RC_FAST, 2=PLL_F25M). **Auf Rev<3.0 ist das ZUGLEICH die PLL-Ref-Quelle.**
- `PERI_CLK_CTRL03` `+0x3c`:
  - `reg_mipi_dsi_dphy_cfg_clk_en`  = **BIT(0)**
  - `reg_mipi_dsi_dphy_pll_refclk_en` = **BIT(1)**
  - `reg_mipi_dsi_dpiclk_src_sel`   = **[6:5]** (0=XTAL,1=PLL_F240M,2=PLL_F160M,3=APLL)
  - `reg_mipi_dsi_dpiclk_en`        = **BIT(7)**
  - `reg_mipi_dsi_dpiclk_div_num`   = **[15:8]** (div-1)
  - (NUR Rev≥3.0, ver3: `pll_refclk_src_sel`[18:16], `pll_refclk_div_num`[26:19] — auf
    unserem Board vermutlich NICHT, Rev über efuse beim Flash prüfen.)

### Chip-Revision (WICHTIG für Taktpfad)
Ref-Projekt firmware-p4 nutzt `CONFIG_ESP32P4_REV_MIN_100` → esp-idf-Pfad = `CHIP_SUPPORT_MIN_REV < 300`
⇒ **PLL-Ref-Quelle == PHY-Cfg-Quelle** (gemeinsames `peri_clk_ctrl02` bit31:30), und
`set_phy_pll_ref_clock_div` existiert NICHT. Echte Silizium-Rev beim Flash via `esptool chip_id`
bestätigen, bevor der ver3-Pfad verwendet wird.

## WICHTIGER FUND: Scanout läuft über DW-GDMA, nicht über eine simple BRG-DMA
`esp_lcd_panel_dpi.c` zeigt: Der Framebuffer wird NICHT von der BRG selbst aus einer
FB-Adresse geholt. Stattdessen speist die separate **DW-GDMA**-Engine (Link-Listen,
`dw_gdma`) den FB kontinuierlich in die BRG-MEM-FIFO (`dst=0x50105000`, burst FIXED,
width 64, burst_items 256, self-flow-controller). Der DMA-Fertig-Callback re-armt die
Link-Liste → Dauer-Refresh. **Das ist ein ganzer zusätzlicher Peripherie-Block.**
BRG-Config dazu: `num_pixel_bits=h*v*bpp`, `underrun_discard=h_size`, in/out-Color-Format,
`flow_controller=DMA`, `multi_block_number`, `burst_len=256`, `empty_threshold=1024-256`,
`enable`, `update_dpi_config`, `enable_dpi_output`.

## DESHALB: Zweistufiger Bring-up (De-Risking)
**Stufe 1 — Farbbalken OHNE Framebuffer/DMA (validiert den gefährlichsten Teil):**
LDO + Takte + DSI-Host + D-PHY-PLL + JD9165-DCS-Init + DPI-Video-Timing + **host-interner
Pattern-Generator** (`vid_mode_cfg.vpg_en=1, vpg_mode=0, vpg_orientation=0/1` →
vertikale/horizontale Farbbalken, erzeugt vom Host selbst — KEIN BRG, KEINE DW-GDMA,
KEIN FB nötig). Ziel: Bild/Balken auf dem Panel ⇒ PHY-Timing, Panel-Init, DPI-Timing bewiesen.
**Stufe 2 — echter Scanout + /dev/fb0:** Pattern aus, BRG + DW-GDMA aus reserviertem
PSRAM-FB (0x49C00000) scharf schalten, `register_framebuffer` → fbcon.

Pattern-Register bestätigt: `mipi_dsi_host_ll_dpi_set_pattern_type` schreibt nur
`vid_mode_cfg` (DW VID_MODE_CFG @0x38): vpg_en/vpg_mode/vpg_orientation.

## DSI-PHY-LDO — AUFGELÖST (PMU ext_ldo, 2026-12-26)
DSI-PHY braucht interne LDO **Kanal 3** @2500mV. Abbildung: ldo_id=3 → unit=LDO_ID2UNIT(3)=2
→ `index_array[2]=1` → **`PMU.ext_ldo[1]`**. PMU-Basis = `LPAON(0x50110000)+0x5000` =
**`0x50115000`**. ext_ldo[0] = PMU+0x1b8/ana+0x1bc, Stride 8 ⇒ **ext_ldo[1] reg=`0x501151c0`,
ana=`0x501151c4`**.
- `pmu_ext_ldo` (0x1c0) Bits: force_tieh_sel **b7**, xpd **b8**, tieh_sel **[11:9]**,
  tieh_pos_en **b12**, tieh_neg_en **b13**, tieh **b14**, target1 **[22:15]**, target0 **[30:23]**.
- `pmu_ext_ldo_ana` (0x1c4) Bits: mul **[25:23]**, en_vdet **b26**, en_cur_lim **b27**, dref **[31:28]**.
- Enable-Sequenz (ldo_ll): force_tieh_sel=1 (SW), tieh_sel=0, tieh=0 (=Vref*Mul), dann
  dref+mul setzen, dann xpd=1.
- **Spannungswert 2500mV (unkalibriert K=1,Vos=0,C=1): dref=9, mul=6 → exakt ~2500mV.**
  Optional per efuse rd_mac_sys_3/4 (VO4 K/Vos/C) kalibrieren; für First-Light reicht unkalibriert.

## Stufe-1-Rezeptur — ALLES AUFGELÖST (2026-12-26)
- **DW-Host-Offsets+Bits bestätigt** aus eigenem Baum `drivers/gpu/drm/bridge/synopsys/dw-mipi-dsi.c`
  (identisch zu esp-idf): PWR_UP@0x04 POWERUP=BIT(0); DPI_COLOR_CODING@0x10 (RGB565 = Wert **0x0**
  = DPI_COLOR_CODING_16BIT_1); DPI_CFG_POL@0x14 (alle aktiv-high → 0); MODE_CFG@0x34
  (ENABLE_VIDEO_MODE=0 / ENABLE_CMD_MODE=BIT(0)); **VID_MODE_CFG@0x38: VPG_ENABLE=BIT(16),
  VPG_MODE=BIT(20), VPG_HORIZONTAL=BIT(24)**, burst type [1:0] (BURST=0x2), LP-Enables [13:8]=0x3f,
  LP_CMD=BIT(15); VID_PKT_SIZE@0x3c; VID_HSA/HBP/HLINE@0x48/4c/50; VID_VSA/VBP/VFP/VACTIVE@0x54..0x60;
  GEN_HDR@0x6c, GEN_PLD_DATA@0x70, CMD_PKT_STATUS@0x74 (GEN_CMD_FULL=BIT(1), GEN_PLD_W_FULL=BIT(3),
  GEN_CMD_EMPTY=BIT(0)); LPCLK_CTRL@0x94 (PHY_TXREQUESTCLKHS=BIT(0), AUTO_CLKLANE=BIT(1));
  PHY_RSTZ@0xa0 (ENFORCEPLL=BIT(3), ENABLECLK=BIT(2), UNRSTZ=BIT(1), UNSHUTDOWNZ=BIT(0));
  PHY_IF_CFG@0xa4 (STOP_WAIT_TIME<<8, N_LANES=(n-1)); PHY_STATUS@0xb0 (LOCK=BIT(0),
  STOP_STATE_CLK_LANE=BIT(2)); PHY_TST_CTRL0@0xb4 (TESTCLK=BIT(1), TESTCLR=BIT(0));
  PHY_TST_CTRL1@0xb8 (TESTEN=BIT(16), TESTDIN[7:0]).
- **PHY-Test-IF-Schreibverfahren** (mipi_dsi_phy_ll): `TST_CTRL0=(level<<1)|clear`,
  `TST_CTRL1=(1<<16)|(addr&0xff)` (Adresse), `TST_CTRL1=(val&0xff)` (Wert, testen=0).
  Sequenz je Reg: clk0 → addr → clk1 → clk0 → val → clk1 → clk0.
- **PHY-PLL fest:** Ref-Takt = **PLL_F20M = 20 MHz** (rev<v3 LEGACY-Default, bestätigt
  clk_tree_defs.h). Algorithmus (f_vco=M/N·f_ref) ⇒ für 750 Mbps **N=2, M=75 (exakt 750.0)**.
  PHY-Regs: `0x44=hs_freq_sel<<1` mit **hs_freq_sel=0x19** (Range [750,799)); `0x19=0x30`;
  `0x17=N-1=1`; `0x18=(M-1)&0x1F=0x4a&0x1f=0x0a`; dann `0x18=0x80|((M-1)>>5)=0x80|2=0x82`.
- **Silizium-Rev** noch via esptool beim Flash gegenprüfen (nur Absicherung des ver1-Taktpfads).

## STUFE 1 GEFLASHT + SOFTWARE-SEITIG ERFOLGREICH (2026-12-26)
Treiber `drivers/video/fbdev/esp32p4-dsi.c` geschrieben, kompiliert sauber, in Kbuild
(CONFIG_FB_ESP32P4_DSI=y) + DTS-Knoten `dsi@500a0000 compatible="esp,esp32p4-dsi"`.
Kernel (Image 6611128 B) + DTB geflasht (--kernel-only, reversibel). Boot-Log:
```
esp32p4-dsi 500a0000.dsi: ESP32-P4 DSI stage-1 bring-up (JD9165 1024x600)
esp32p4-dsi 500a0000.dsi: PHY PLL locked, lanes stopped (status 0x000015bd)
esp32p4-dsi 500a0000.dsi: JD9165 init sequence sent (50 commands)
esp32p4-dsi 500a0000.dsi: stage-1 done: video mode + VPG on, backlight on
```
⇒ LDO+Takte+PHY-PLL(Lock+Lanes-Stop 0x15bd)+50 DCS-Kommandos(kein Timeout)+VPG+BL
ALLE software-seitig ok BEIM ERSTEN VERSUCH. Backup: .config.bak-predsidrv-20261226.
**STUFE 1 VISUELL BESTÄTIGT (2026-12-26): FARBBALKEN AUF DEM PANEL.** Der entscheidende Fix:
Panel-Init-Kommandos müssen im **LP-Modus** gesendet werden → `CMD_MODE_CFG=CMD_MODE_ALL_LP`
(0x68, alle *_TX_LP-Bits) VOR der DCS-Sequenz setzen. Mit HS-Init (Default 0) blieb das Panel
schwarz (Backlight an), weil das JD9165 die Init nicht annahm/kein DISPON. Außerdem gesetzt:
kontinuierlicher HS-Takt (LPCLK_CTRL=PHY_TXREQUESTCLKHS, kein AUTO) + Non-Burst-Sync-Pulses.
Backlight-Polarität GPIO23 und Reset GPIO27 waren von Anfang an korrekt; DPI-Takt F160M-Annahme
war ok (nicht die Ursache). ⇒ komplette selbstgeschriebene DSI-Strecke (LDO/Takte/DW-Host/
D-PHY-PLL 750Mbps/JD9165-Init/DPI-Timing/VPG) läuft auf NoMMU-Linux.

NÄCHSTER ZUG: **Stufe 2** — VPG aus, echter Scanout: BRG + DW-GDMA aus reserviertem PSRAM-FB
(0x49C00000) + `register_framebuffer` → /dev/fb0 → fbcon (Konsole aufs Panel). Danach Schritt 3
Touch/OSK (GPIOLIB + i2c-gpio + goodix + uinput; osk.bflt liegt bereit).

## Status (vor Stufe-1-Flash)
Komplette Takt-/Basis-/Scanout-Karte extrahiert (2026-12-26). Zweistufige Strategie steht
(Stufe 1 = Pattern-Generator-Farbbalken). NOCH NICHT implementiert/geflasht. Nächster Zug:
Treiber `drivers/video/fbdev/esp32p4-dsi.c` (Stufe 1) schreiben — AUSSERHALB von Kbuild bis er
kompiliert — dann Config/DTS → bauen → Warm-Reset-Zyklus (wie WLAN) → iterieren bis Balken,
danach Stufe 2 (BRG+DW-GDMA+fbcon). Touch/OSK bleibt SCHRITT 3.
