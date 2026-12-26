# ESP32-P4 nativer Linux-Port — Arbeitsstand & Registerkarte

Ziel (vom User bestätigt: „voll pushen, auf HW testen"): den NoMMU-Linux-6.12-Kernel
nativ auf dem ESP32-P4 booten — mindestens „first sign of life" (frühe Konsolen-
ausgabe über USB-Serial-JTAG), danach so weit wie möglich Richtung Login.

## Vier Teilaufgaben (Reihenfolge)
1. **USB-Serial-JTAG earlycon** — Konsole ist `/dev/ttyACM0` (USJ), NICHT UART0.
   Der vorhandene earlycon (`esp32_uart_early.c`, UART0) liefert keine Ausgabe auf ttyACM0.
2. **Kernel-Relink auf feste PSRAM-Adresse** — aktuell `CONFIG_PAGE_OFFSET=0x80000000`
   (QEMU). NoMMU = positionsabhängig → `CONFIG_PHYS_RAM_BASE_FIXED=y` +
   `PHYS_RAM_BASE`/`PAGE_OFFSET` auf die PSRAM-Exec-Adresse setzen, die der Shim reserviert.
3. **SYSTIMER-Clocksource** — Ersatz für fehlenden CLINT. Sonst Hang kurz nach earlycon.
4. **Interrupt-Matrix-irqchip** — Ersatz für fehlenden PLIC.

Danach: Shim `SHIM_DO_JUMP=1`, Kernel+DTB in feste PSRAM-Region, flashen, aufnehmen.

## Registerkarte ESP32-P4 (aus ESP-IDF v5.4.3, soc/esp32p4/register/hw_ver1)
Peripherie-Basis `DR_REG_HPPERIPH1_BASE = 0x500C0000`.

### USB-Serial-JTAG  (Basis = 0x500C0000 + 0x12000 = **0x500D2000**)
- `EP1_REG`        @ +0x00 = **0x500D2000** — FIFO: Byte in Bits[7:0] schreiben (RDWR_BYTE)
- `EP1_CONF_REG`   @ +0x04 = **0x500D2004**
  - `WR_DONE`                = BIT(0)  — nach Bytes setzen → FIFO flushen/senden
  - `SERIAL_IN_EP_DATA_FREE` = BIT(1)  — RO, 1 = Platz im IN-FIFO (vor Schreiben pollen)
- earlycon-Schreiblogik: warte auf DATA_FREE=1 → Byte(s) in EP1_REG → WR_DONE=1.
  Hinweis: ohne angeschlossenen USB-Host kann DATA_FREE nie frei werden → Timeout-Zähler
  einbauen, damit earlycon nicht hängt, wenn kein Host dranhängt.

### SYSTIMER  (Basis = 0x500C0000 + 0x22000 = **0x500E2000**)  → Clocksource-Quelle
- `CONF_REG`           @ +0x00 = 0x500E2000
  - `TIMER_UNIT0_WORK_EN`       = BIT(30) (default 1)
  - `TIMER_UNIT0_CORE0_STALL_EN`= BIT(28) — auf 0 lassen (nicht bei CPU-Stall anhalten)
- `UNIT0_OP_REG`       @ +0x04 = 0x500E2004
  - `TIMER_UNIT0_UPDATE`      = BIT(30) — schreiben, dann auf …
  - `TIMER_UNIT0_VALUE_VALID` = BIT(29) — … poll bis 1, dann VALUE_LO/HI lesen
- `UNIT0_VALUE_HI_REG` @ +0x40 = 0x500E2040  (20 bit)
- `UNIT0_VALUE_LO_REG` @ +0x44 = 0x500E2044  (32 bit)
- Lesesequenz: UPDATE=1 → warte VALUE_VALID → {HI,LO} zu 52/64-bit zusammensetzen.
- Takt: SYSTIMER zählt mit **16 MHz** auf dem P4 (XTAL/… ; vor Clocksource-Register
  verifizieren — clocksource `mult/shift` daraus ableiten). TODO: Takt in HW bestätigen.
- Clocksource ist monoton, 52-bit → als `clocksource.read()` (nur LO 32-bit reicht für
  den Anfang; besser 64-bit über HI:LO). Kein Clockevent nötig für reine Boot-Sichtbarkeit,
  aber für scheduler tick später Comparator-Target + Interrupt über die Matrix.

### Interrupt-Matrix  (INTERRUPT_CORE0 = 0x500C0000 + 0x16000 = **0x500D6000**)
- Jede Peripherie-IRQ-Quelle hat ein MAP-Register, das sie auf eine der 32 CPU-IRQ-
  Linien des Kerns legt. irqchip muss: Quelle→CPU-Linie mappen, maskieren/entmaskieren.
- Offsets/Quellenliste: `register/hw_ver1/soc/interrupt_reg.h` + `soc/interrupts.h`
  (noch im Detail auszulesen — TODO morgen). Mainline hat KEINEN Treiber dafür.

## Build-Fakten (bekannt)
- Kernel: `kernel/linux-6.12/`, Config-Snapshot `kernel/rv32_nommu_6.12.config`.
- earlycon-UART0 (alt): `drivers/tty/serial/esp32_uart_early.c`, compile-only.
- Shim: `loader/esp-idf-shim/` — lädt Partitionen kernel/dtb nach PSRAM (heap_caps_malloc,
  MALLOC_CAP_SPIRAM), `esp_cache_msync` C2M, Sprung in `kernel_jump.c` (a0=hartid,
  a1=dtb, mie=0, mstatus.MIE=0, `fence rw,rw`). Gate: `SHIM_DO_JUMP` (default 0).
  OFFEN im Shim: feste, reservierte PSRAM-Region statt malloc-Zeiger (TODO #1), damit
  die Adresse zum Kernel-Relink passt; DTB /memory + /chosen(earlycon) setzen.
- Flash-Layout (partitions.csv): kernel@0x110000(6M), dtb@0x710000(64K), rootfs@0x720000(4M).
- Toolchains: Kernel-Build riscv32 (nommu), USERSPACE riscv32-buildroot-linux-uclibc gcc 14.3.0.
- Chip-Rev v1.0, ROM esp32p4-eco2 → hw_ver1-Register verwenden (ggf. gegen hw_ver3 prüfen).

## Nächster Schritt morgen
1. USJ-earlycon schreiben (`esp32usj_early.c`, OF_EARLYCON "esp,esp32p4-usj" +
   EARLYCON_DECLARE "esp32usj", cmdline `earlycon=esp32usj,mmio32,0x500d2000`).
2. interrupt_reg.h/interrupts.h auslesen → irqchip-Registerdetails vervollständigen.
3. Feste PSRAM-Region im Shim reservieren → Kernel darauf relinken → DTB /memory anpassen.
4. clocksource + irqchip-Treiber schreiben, in Kernel-Config/Makefile wiren.
5. SHIM_DO_JUMP=1, bauen, flashen (/dev/ttyACM0), Konsole aufnehmen.
