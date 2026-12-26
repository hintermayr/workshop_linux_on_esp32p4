# USB-Massenspeicher-Inbetriebnahme (Variante 3, NoMMU-Linux) — 21. Dezember 2026

Ziel: Weil der microSD-*Slot* hardware-defekt ist (siehe
`2026-12-20-ssh-root-causes.md` und Buch Kap. 29), einen **USB-Stick** als
persistenten Datenträger unter Linux nutzbar machen — `/dev/sda`, mount, write/read.
Nicht hardware-blockiert, da der ESP32-P4 einen USB-2.0-HS-OTG-Controller hat und
Variante 4 (Cyberdeck) auf demselben Board USB-Host-MSC fährt.

## Hardware-Fakten (aus ESP-IDF-Headern + live aus dem Controller gelesen)
- Controller: **USB_DWC_HS** = Synopsys DWC2, Basis **0x50000000**
  (`esp32p4.peripherals.ld: PROVIDE(USB_DWC_HS = 0x50000000)`), interne **UTMI-PHY**.
- Interrupt: **ETS_USB_OTG_INTR_SOURCE = 93** (direkt nach ETH_MAC=92 im P4-Enum).
- FIFO-RAM gesamt: **896 Worte** (GHWCFG3 @0x5000004c = 0x03805eb5 → DFIFO-Tiefe 0x0380),
  live gelesen. GRXFSIZ=0x214 (532), GNPTXFSIZ-Tiefe=0x100 (256).

## Software-Änderungen (alle im Baum)
1. **Shim** (`loader/esp-idf-shim/main/boot_shim.c`, `SHIM_INIT_USB=1`):
   `shim_bring_up_usb()` ruft `usb_new_phy({CTRL_OTG, TARGET_UTMI, MODE_HOST,
   SPEED_HIGH})` (aktiviert Bus-Takt + UTMI-PHY + Host-Modus), maskiert die
   DWC-Interrupts und routet Matrix-Quelle 93 → **CLIC id 25**
   (`*(0x500d6000 + 4*93) = 25`).
2. **Kernel-Config**: USB_SUPPORT, USB, USB_DWC2, USB_DWC2_HOST, NOP_USB_XCEIV,
   SCSI, BLK_DEV_SD, USB_STORAGE. (VFAT/FAT/MSDOS_PARTITION waren von der SD-Arbeit
   schon an → ein FAT-Stick wird direkt mountbar.)
3. **Kernel dwc2-Param-Satz** (`drivers/usb/dwc2/params.c`): neues compatible
   `espressif,esp32p4-usb` mit Host-FIFOs **384/256/240 (Summe 880 ≤ 896)** und
   **PIO-Modus** (`host_dma=false`, UTMI 16-bit, HS, power_down=NONE). Nötig, weil
   der generische Dynamic-FIFO-Algorithmus ~1548 Worte will und mit
   `invalid fifo sizes` aussteigt. Vorbild: Sophgo CV1800 (RISC-V, auch PIO).
4. **DTS** (`dts/esp32p4-boot.dts`): Knoten `usb@50000000`,
   `compatible = "espressif,esp32p4-usb","snps,dwc2"`, `reg = <0x50000000 0x40000>`,
   `interrupts = <25 4>`, `dr_mode = "host"`, `dma-noncoherent`.

## Stand (verifiziert auf dem Board)
- `dwc2 50000000.usb: DWC OTG Controller` / `irq 25, io mem 0x50000000` — lädt sauber.
- `invalid fifo sizes` ist **weg** (Param-Satz greift). Root-Hub kommt hoch.
- GUSBCFG=0x2000140f → UTMI 16-bit, HS, **Force-Host** (bit29). HPRT=0x00001000 →
  **PrtPwr=1, PrtConnSts=0**: Port mit Strom, aber **kein Gerät erkannt**.

## Ursache von Connect=0: Hardware-Jumper H3 (kein Softwareproblem)
Der P4-USB läuft über den **FSUSB42-Mux (U15)**, dessen SEL-Pin zwischen zwei Pfaden
umschaltet (`SEL: H→2; L→1`):
- **SEL LOW → HSD1 → Netz `USB_P/USB_N` → CH334F-Hub (U14) → die 4 USB-A-Ports = HOST.**
- SEL HIGH (Default, R37 47K zieht auf VBUS_OUT) → HSD2 → Netz `USBHSD1` (andere Buchse).

SEL wird vom **3-Pin-Jumper H3** gesetzt (Pin2=SEL, Pin1→R46/0R→GND, Pin3→VBUS_OUT-Seite;
Silk „HOST/DEVICE" am Type-A-Port). Für den Stick im USB-A-Port muss **H3 auf HOST
(SEL LOW)** stehen. Das ist rein Hardware — kein GPIO greift auf SEL zu, Software kann
es nicht umschalten. (Quelle: Board-Schaltplan ESP32-P4-Module-DEV-KIT; Waveshare-Doku
Item 12/13 „switched through jumper caps" / „USB OTG function switch pin header".)

## Kniff/Falle festgehalten
- **GPIO35 ist EMAC TXD1**, NICHT der Mux-Select. Ein Versuch, GPIO35 als
  Mux-Select zu treiben, legte das Ethernet lahm („No route to host"); sofort
  zurückgenommen. Die Schaltplan-Textextraktion (pdftotext) hatte GPIO35 falsch beim
  FSUSB42 platziert — nur das hochaufgelöste Rendern der USB-Sektion klärte, dass H3
  (nicht ein GPIO) den Mux steuert.

## Offen
- H3 physisch auf HOST → Reset → `/dev/sda` → mount → write/read → reales Ergebnis
  hier, in BUILD.md und im Buch (Kap. 29 / eigene USB-Sektion) nachtragen.
- Falls PIO zickt: `host_dma=true` + `dma-noncoherent` (wie EMAC/SDMMC) probieren.

## Nachtrag (2026-12-21, spät): Schaltplan-Verifikation — Verdrahtung ist korrekt

Nach wiederholtem SE0 (HPRT=0x00001000, PrtLnSts=00) in *jeder* Port-/Jumper-Stellung
habe ich den Waveshare-Schaltplan hochauflösend neu vermessen (PIL-Crops der
ESP32-P4-Module-DEV-KIT-Seite). Ergebnis — zwei zuvor vermutete Ursachen sind
**widerlegt**, die Verdrahtung ist korrekt:

**Pad-Mapping (Modul-Pins, verifiziert mit Zoom auf Pins 45–54):**
- Pin 49 = internes Signal **DP**, Netz **USBD_P**
- Pin 48 = internes Signal **DM**, Netz **USBD_N**
  → die **dedizierten HS-UTMI-Pads** gehen als USBD_P/N an den FSUSB42-Mux → USB-A-Ports.
  Unser dwc2 @ 0x50000000 (USB_DWC_HS) treibt **genau diese Pads** — korrekter Controller.
- Pin 51/50 = **GPIO25/GPIO24**, Netz **USB1P1_P/N** → USB1.1-Type-C-Device-Port (irrelevant für Host).
  (ESP-IDF `components/soc/esp32p4/usb_dwc_periph.c`: HS-PHY „is not mapped to any GPIO";
   FS-PHY intern auf GPIO26/27. Bestätigt: HS = dedizierte Pads = USBD = Host-Ports.)

  Frühere Doku-Notiz „USBD = Pins 48/49 = HS" war im Ergebnis richtig, die
  zwischenzeitliche Gegenthese „Host-Ports hängen an GPIO24/25" war ein Lesefehler
  (Pin-Labels um zwei Positionen verschoben) und ist hiermit korrigiert.

**VBUS der A-Ports — dauerhaft an (widerlegt „keine VBUS"):**
- U6 = DIO7003HCST5 Load-Switch. IN = VCC_5V, OUT = **VBUS_OUT** (C22/C23 2×100µF).
- EN (Pin 4) über **R25 10K fest auf VCC_5V** gezogen → Switch **immer ein**, kein GPIO-Gate.
- Da das Board läuft (SSH/Ethernet aktiv), ist VCC_5V und damit VBUS_OUT an allen A-Ports präsent.

**Port-Map (verifiziert an J2/J8, „双层USB母座" = Doppelstock-A-Buchse):**
- J2-oben = USB1_P/N  → Hub U14 Port 1   (SEL **low**)
- J2-unten = USB2_P/N → Hub U14 Port 2   (SEL **low**)
- J8-oben = USB3_P/N  → Hub U14 Port 3   (SEL **low**)
- J8-unten = **USBHSD1_P/N** → FSUSB42 HSD2 **Direkt-Port** (SEL **high**, 47K-Default)

**Mux FSUSB42 (U15):** common D+/D- (Pin 1/2) = USBD_P/N (P4-HS). SEL (Pin 10):
`H→2 (HSD2=Direkt-Port J8-unten)`, `L→1 (HSD1=Hub-Upstream)`. OE (Pin 8) aktiv-low = fest ein.
SEL-Default = **high** (R37 47K von VBUS_OUT); H3-Jumper zieht SEL via R46 0R optional auf GND (→ Hub).
Hub U14 (CH334F) hat Quarz X1 12 MHz.

**Schlussfolgerung:** Keine Software-/Verdrahtungs-Ursache mehr offen. Der verbleibende
Blocker ist, dass ein Gerät beim **Boot** in genau der Buchse stecken muss, die die
**aktuelle SEL-Stellung** bedient:
- SEL **high** (Default) → nur **J8-unten** aktiv.
- SEL **low** (H3 auf GND) → **Hub** = J2-oben/unten + J8-oben (3 Ports gleichzeitig).

Nächster Schritt: systematischer Boot-Sweep (Hotplug zählt im PIO-Modus nicht) —
Stick je Port einstecken, booten, HPRT/`/dev/sda` prüfen; bei Bedarf H3 umstecken.
RW-Test (`usb_mount_test.sh`) steht bereit, sobald `/dev/sda` erscheint.

## GELÖST (2026-12-21, Nacht): USB-Massenspeicher läuft — Ursache war fehlendes IRQ-Matrix-Routing im dwc2

Nach der Schaltplan-Verifikation (Verdrahtung korrekt) steckte der Nutzer den Stick in
den **Direkt-Port (J8-unten, USBHSD1)** und bootete. Erstmals sprang HPRT von `0x00001000`
(SE0) auf **`0x00021403`** — **PrtConnSts=1, PrtConnDet=1**, ein Gerät war elektrisch da.
Aber keine Enumeration, kein `/dev/sda`.

**Diagnose (live über `p4mem`):**
- `/proc/interrupts`: IRQ 25 (dwc2) Zähler = **0**, obwohl 20/22/24/26 feuerten.
- DWC-Register: `GAHBCFG=0x3` (GlblIntrEn=1), `GINTMSK=0xf3000816` (PrtInt bit24 **unmaskiert**),
  `GINTSTS=0x05000021` (PrtInt bit24 **pending**). Der Core trieb seine IRQ-Leitung korrekt.
- Interrupt-Matrix: `*(0x500d6000 + 4*93)` (USB-Source) = **`0x00000000`** — **nicht geroutet**,
  während EMAC (`*(..+4*92)` = `0x16` = 22) korrekt stand.

**Ursache:** Der Shim setzt `matrix[93]=25` (Boot-Log: „USB-OTG HS up … IRQ src 93 -> CLIC 25"),
aber der Linux-CLIC-Treiber **löscht die Matrix beim Boot**, und **jeder peripherie-Treiber
re-routet seine Quelle selbst** (Boot-Log: „routed EMAC matrix source 92 -> CLIC id 22",
„UART0 matrix src31 -> CLIC 26", „routed SDMMC matrix source 23 -> CLIC id 24"). Der
**mainline-dwc2-Treiber kennt die ESP32-P4-Matrix nicht** → Source 93 blieb ungeroutet →
IRQ 25 feuerte nie → der pending Port-Connect-Interrupt wurde nie bedient → keine Enumeration.

**Live-Beweis:** `printf '\x19' | dd of=/dev/mem bs=1 seek=$((0x500d6174)) count=1` setzte
`matrix[93]=0x19`. Sofort: IRQ-25-Zähler 0 → 23k, HPRT `0x00001005` (**PrtEna=1**),
`/dev/sda` + `/dev/sda1` erschienen, FAT32 mountete, `df` las echten Inhalt (28,5 G, 7,5 G belegt).

**Dauerhafter Fix** (`drivers/usb/dwc2/platform.c`): Routing-Glue nach Vorbild von
`dw_mmc-pltfm.c`/`dwmac-esp32p4.c` — `esp32p4_dwc2_route_irq()` schreibt beim **Probe**
(vor jedem `request_irq`) `clic_id` (aus DT „interrupts") an `0x500d6000 + 4*93`, gated auf
`CONFIG_ESP32P4_NONCOHERENT` und compatible `"espressif,esp32p4-usb"`. Kernel neu gebaut
(Image 6242032 B, passt in 6-MiB-Partition), kernel-only geflasht, Reboot.

**Ergebnis nach dem Fix (sauberer Boot, Stick im Direkt-Port):**
```
dwc2 50000000.usb: routed USB matrix source 93 -> CLIC id 25
usb 1-1: new high-speed USB device number 2 using dwc2
usb-storage 1-1:1.0: USB Mass Storage device detected
scsi 0:0:0:0: Direct-Access     KUKA_USB 0000402631 V00
sd 0:0:0:0: [sda] 59725824 512-byte logical blocks: (30.6 GB/28.5 GiB)
sd 0:0:0:0: [sda] Attached SCSI removable disk
```
Mount-/Schreib-/Lese-Test (busybox über SSH):
```
mount -t vfat /dev/sda1 /mnt/usb   -> MOUNT_OK
echo "P4_NOMMU_USB_RW_49_89" > /mnt/usb/p4test.txt; sync
cat /mnt/usb/p4test.txt            -> P4_NOMMU_USB_RW_49_89   >>> RW_MATCH_OK <<<
df -h /mnt/usb                     -> /dev/sda1 28.5G 7.5G used 26%
```
**Persistenz-Beweis:** nach `umount` + frischem `mount` ist `p4test.txt` byte-identisch
noch da. IRQ 25 wächst nur mit echter I/O (PIO-Modus), **kein Storm** (idle: 23118→23118).
`dmesg` sauber (kein Oops/BUG/USB-Fehler).

**Bekannter kosmetischer Wermutstropfen:** busybox-Applets (`od`, `ls`, `umount`) geben beim
**Exit** „Segmentation fault" aus (uClibc/NoMMU-Quirk) — der jeweilige Vorgang (z. B. das
Aushängen) ist dabei **erfolgreich**; Kernel-dmesg bleibt sauber, keine Datenbeschädigung.
Separat vom USB-Pfad, nicht blockierend.

**Fazit:** Der zweite Speicherpfad ist erreicht — **ein USB-Stick ist unter NoMMU-Linux auf
dem ESP32-P4 enumeriert, gemountet und schreib-/lese-verifiziert.** Der SD-Slot bleibt
hardware-defekt (Kapitel 29), USB ist der funktionierende Ersatz. Der eine fehlende
Baustein war das IRQ-Matrix-Routing, das mainline-dwc2 nicht kennt — dieselbe Klasse
Fix wie bei EMAC/SDMMC/UART.
