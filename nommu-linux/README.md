# Variante B — Natives NoMMU-Linux (uClinux) auf dem ESP32-P4

> **Aktueller Stand (2026-12-18): Das NoMMU-Linux bootet jetzt auf echter
> ESP32-P4-Hardware bis zur BusyBox-Login-Shell** — nicht mehr nur unter QEMU.
> Ein ESP-IDF-**Boot-Shim** (M-Mode-App) ersetzt die auf dem P4 fehlenden
> SBI/CLINT/PLIC: er bringt Takt und PSRAM hoch, kopiert Kernel + Device-Tree
> ins PSRAM, setzt PMP und springt nach Linux. Interrupts laufen über den
> **CLIC**, der Tick über den **SYSTIMER**, der User/Kernel-Schutz über **PMP**.
> Konsole (USB-Serial-JTAG), Login und Shell funktionieren; `ls`, `mount`,
> `ifconfig` usw. laufen auf dem Board. Ethernet- (dwmac) und SD- (dw_mmc)
> Treiber sind integriert und board-seitig geprüft.
>
> Der Boot ist **zuverlässig (20/20 Kaltstarts)**, Timer/`sleep`/Shell stabil;
> Idle läuft per Busy-Poll, da `wfi` auf dem CLIC nicht aufweckt (Effizienz-,
> kein Stabilitätsthema).
>
> **Noch offen / ehrlich:** die End-to-End-Hardware-Bestätigung — ein echter
> DHCP-Lease (braucht einen DHCP-Server im Netz) und eine funktionierende
> SD-Karte (die bisherige Karte antwortet auf kein Kommando). **XIP-Ausführung** aus dem Flash ist
> auf RISC-V mit Mainline-GCC nicht erreichbar (PC-relativer GOT-Zugriff greift
> ins unrelozierte Flash-GOT); nur XIP-**Daten** via romfs funktionieren.
> Build / Flash / Validierung: siehe [`BUILD.md`](BUILD.md)
> (`./build-all.sh`, `./flash-all.sh`, `tools/hw-validate.py`).
>
> *Die folgenden Abschnitte stammen aus der QEMU-Phase und beschreiben Aufbau,
> Toolchain und Hintergründe korrekt; ihre Status-Aussagen („nur QEMU",
> „P4-Port offen", „CLINT/PLIC/SBI fehlen") sind durch den obigen Stand überholt.*

> **Ehrlicher Status (QEMU-Phase, historisch): Ein vollständiges NoMMU-Linux
> läuft — unter QEMU, NICHT auf dem ESP32-P4.** Kernel, uClibc-ng und BusyBox
> sind real gebaut und booten zusammen bis zum Login-Prompt. Was zum echten P4
> fehlt, ist ausschließlich der **hardware-spezifische Port** (Timer-/Interrupt-
> Treiber, Boot-Shim) — siehe Blocker 2/3 unten.

## Was real gebaut wurde & FUNKTIONIERT ✅
- **Toolchain:** `riscv32-buildroot-linux-uclibc-gcc 14.3.0` (uClibc-ng, ilp32),
  Buildroot **2026.02.3** (ältere 2025.02 scheitert am Host-`m4` unter GCC 15).
- **Rootfs:** `_buildroot/output/images/rootfs.cpio` (~835 KB), BusyBox als echtes
  **bFLT** (NoMMU-FLAT) RV32-Binary (`file` → `BFLT executable … ram gotpic`).
- **Kernel:** Mainline **Linux 6.12** als **RV32 / NoMMU / M-Mode**:
  `kernel/linux-6.12/arch/riscv/boot/Image` (~2,2 MB), ELF32, Entry 0x80000000.
- **Boot verifiziert unter QEMU** (`scripts/02_qemu_boot.sh`): erreicht Userspace —
  `Run /init as init process`, `This architecture does not have kernel memory
  protection.`, dann `Welcome to Buildroot` / `buildroot login:`.
  Vollständiges Log: `kernel/qemu-boot-6.12-rv32-nommu.log`.

### Reproduzieren
```bash
cd nommu-linux
scripts/01_fetch_buildroot.sh && \
  (cd _buildroot && make BR2_EXTERNAL=$PWD/../buildroot_ext \
     BR2_DEFCONFIG=$PWD/../buildroot_ext/board/esp32p4/nommu_rv32_defconfig defconfig && make)
# Kernelquelle holen (siehe unten), dann:
scripts/03_build_kernel.sh      # baut vmlinux + Image
scripts/02_qemu_boot.sh         # bootet unter QEMU bis zum Login
```
Kernelquelle (einmalig):
```bash
cd nommu-linux/kernel
wget https://cdn.kernel.org/pub/linux/kernel/v6.x/linux-6.12.tar.xz
tar -xf linux-6.12.tar.xz
```
Die konkrete Kernel-Konfig ist als `kernel/rv32_nommu_6.12.config` gesichert.

## Der Unterschied QEMU ↔ ESP32-P4
Unter QEMU `virt` liefert die Maschine **CLINT** (Timer) und **PLIC** (Interrupts)
— genau das, was der Mainline-Kernel erwartet. Der ESP32-P4 hat **beides nicht**.
Deshalb bootet dasselbe Image hier, aber auf dem P4 erst nach der Portierungs-
arbeit (Blocker 2/3).

---

## Warum überhaupt NoMMU?

Der ESP32-P4 hat **keine MMU**, nur PMP (Physical Memory Protection). Mainline-
Linux mit virtuellem Speicher läuft darauf also nicht. Linux kann aber *ohne*
MMU laufen (`CONFIG_MMU=n`, historisch „uClinux"). Für RISC-V gibt es dafür
sogar einen Mainline-Präzedenzfall:

- **Kendryte K210** (RV64GC, NoMMU, nur M-Mode) bootet seit Linux 5.8 mainline.

Der ESP32-P4 ist der K210-Situation ähnlich — **aber in RV32** und mit
Espressif-eigener Peripherie. Genau daraus entstehen die Blocker unten.

---

## Erster Schritt des echten P4-Ports: earlycon-Treiber ✅ (kompiliert)

Der erste hardwarespezifische Baustein ist geschrieben:
`kernel/linux-6.12/drivers/tty/serial/esp32_uart_early.c` — ein gepollter,
TX-only **earlycon**-Treiber für die ESP32-UART (UART0 @ **0x500CA000**).
Er lässt den Kernel ganz früh Boot-Meldungen über UART ausgeben, bevor
regulärer Serial-/IRQ-/Clock-Code läuft.

- Register geerdet auf die echten P4-Definitionen aus ESP-IDF:
  FIFO @ `+0x00`, STATUS @ `+0x1C`, `TXFIFO_CNT` = Bits [23:16], FIFO-Tiefe 128.
- Eingebunden via `CONFIG_SERIAL_ESP32_EARLYCON` (Kconfig + Makefile).
- **Verifiziert:** kompiliert sauber, wird in die `__earlycon_table` gelinkt
  (`esp32uart`, `esp,esp32p4-uart`), und die Disassembly bestätigt die korrekten
  Registerzugriffe (STATUS-Lesen @ +0x1C, FIFO-Schreiben @ +0x0).
- Aktivierung: `earlycon=esp32uart,mmio32,0x500ca000,115200n8` auf der Kernel-
  Kommandozeile, oder per DT-Knoten `compatible = "esp,esp32p4-uart"`
  (siehe `dts/esp32p4.dts`).

**Test-Grenze (ehrlich):** Dieser Treiber ist bisher nur *compile-/codegen-
verifiziert*. Er lässt sich **nicht unter QEMU** testen (QEMU `virt` hat keine
ESP32-UART), und auf echtem P4 wird er erst dann etwas ausgeben, wenn der Kernel
überhaupt bis dorthin kommt — also nach Boot-Shim + mindestens einem Timer
(Blocker 2). earlycon ist notwendig, aber allein nicht hinreichend.

## Die echten Blocker (warum es kein fertiges Linux gibt)

Ein Device-Tree allein reicht **nicht**. Linux/RISC-V macht Annahmen, die der
P4 nicht erfüllt:

| # | Linux/RISC-V erwartet | ESP32-P4 Realität | Folge |
|---|------------------------|-------------------|-------|
| 1 | **SBI**-Firmware (OpenSBI) in M-Mode, Kernel in S-Mode | P4 hat **kein S-Mode**, nur M + U | Kernel muss im M-Mode laufen (`CONFIG_RISCV_M_MODE=y`, wie K210). OpenSBI entfällt. |
| 2 | **CLINT** mit `mtime`/`mtimecmp` als Systemtimer | Espressif-**SYSTIMER**, nicht CLINT-kompatibel | Neuer Clocksource-/Clockevent-Treiber nötig (Kernel-Code, kein DT). |
| 3 | **PLIC** als Interrupt-Controller | Espressif-**Interrupt-Matrix / CLIC-artig**, nicht PLIC | Neuer irqchip-Treiber nötig (Kernel-Code). |
| 4 | Standard-16550-UART o. ä. | ESP32-UART mit eigenem Registerlayout | **earlycon geschrieben** (`esp32_uart_early.c`, kompiliert); regulärer Vollkonsolen-/serial-Treiber noch offen. |
| 5 | Kernel liegt im linear adressierbaren RAM | Nutzbares RAM = externes **PSRAM** über Cache/MMU-artige Adress-Mapping-Unit | Frühes Setup muss PSRAM + Cache korrekt initialisieren, bevor der Kernel startet. |
| 6 | RV32 NoMMU-Userspace-Toolchain | — | `musl`/`uclibc-ng` RV32-NoMMU-Toolchain bauen (Buildroot kann das). |

**Kernaussage:** Punkte 2 und 3 sind echte **Kernel-Portierungsarbeit**
(neue Treiber im `arch/riscv`-/`drivers/`-Baum), nicht bloß Konfiguration. Das
ist der Grund, warum „mal eben Linux flashen" nicht geht.

---

## Realistischer Pfad (wenn man es wirklich angeht)

1. **Userspace-Toolchain** bauen: Buildroot mit RV32IMAC, NoMMU, **uClibc-ng**,
   **FLAT**-Binärformat. (RISC-V hat in GCC kein FDPIC; musl braucht eine MMU —
   also bleibt FLAT+uClibc-ng.) → `buildroot_ext/board/esp32p4/nommu_rv32_defconfig`,
   `scripts/01_fetch_buildroot.sh`. **Dieser Teil ist real baubar** und wurde hier
   angestoßen (siehe `_buildroot/`).
2. **Boot-Shim** unter ESP-IDF, der PSRAM + Cache + Takt initialisiert, das
   Kernel-Image ins PSRAM lädt und nach M-Mode-Setup dorthin springt.
   → **baubares Gerüst** in `loader/esp-idf-shim/` (Sprung per `SHIM_DO_JUMP`
   noch aus); Konzept in `loader/README.md`.
3. **Kernel-Konfig** `CONFIG_MMU=n`, `CONFIG_RISCV_M_MODE=y`, RV32, `nommu`-Defconfig
   als Basis (K210-Defconfig als Vorlage).
4. **Neue Treiber schreiben**: SYSTIMER-Clocksource + Interrupt-Matrix-irqchip.
   → das ist die Hauptarbeit, Umfang: Wochen–Monate.
5. **Device-Tree** → `dts/esp32p4.dts` (Skelett vorhanden, unvollständig).
6. Boot über `earlycon`, dann `/init` aus einem initramfs.

Ein bereits laufender **Emulator-Weg** (Linux im RISC-V-Emulator auf dem P4,
real bootbar, nur langsam) ist in der Projektübersicht als „Option A" genannt —
das ist die pragmatische Alternative, wenn das Ziel nur „Linux booten sehen" ist.

---

## Was in diesem Verzeichnis liegt

```
nommu-linux/
├── README.md                     ← dieses Dokument (ehrlicher Status)
├── dts/esp32p4.dts               ← Device-Tree-Skelett (UNVOLLSTÄNDIG, markiert)
├── buildroot_ext/                ← Buildroot-External-Tree
│   ├── external.desc / external.mk / Config.in
│   └── board/esp32p4/nommu_rv32_defconfig   ← RV32 NoMMU / uClibc / FLAT
├── _buildroot/                   ← Buildroot-Checkout (nach fetch; nicht eingecheckt)
├── kernel/
│   ├── linux-6.12/               ← Kernelquelle (nach Download; baut RV32 NoMMU)
│   │     └── drivers/tty/serial/esp32_uart_early.c  ← NEU: P4-earlycon-Treiber
│   ├── rv32_nommu_6.12.config    ← gesicherte Kernel-Konfig
│   └── qemu-boot-6.12-rv32-nommu.log  ← Boot-Protokoll (Beweis)
├── loader/
│   ├── README.md                 ← Konzept des ESP-IDF-Boot-Shims
│   └── esp-idf-shim/             ← baubares Shim-Gerüst (ESP-IDF, Target P4)
└── scripts/
    ├── 01_fetch_buildroot.sh     ← holt Buildroot + zeigt defconfig-Build
    ├── 03_build_kernel.sh        ← baut RV32-NoMMU-Kernel
    └── 02_qemu_boot.sh           ← bootet Kernel+Rootfs unter QEMU
```

Nichts hiervon erzeugt ein bootendes Linux. Es ist das Fundament, auf dem die
eigentliche Portierungsarbeit (Blocker 2/3) aufsetzen müsste.
