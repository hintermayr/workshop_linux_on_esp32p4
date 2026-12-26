# ESP-IDF Boot-Shim für natives Linux auf dem ESP32-P4

Eine kleine ESP-IDF-App, die als **First-Stage** läuft: sie initialisiert (über
ESP-IDF) Takt, Cache und PSRAM, kopiert einen Linux-Kernel + Device-Tree aus dem
Flash ins PSRAM und übergibt im **M-Mode** an Linux.

> **Status: baubares Gerüst.** Der komplette Ablauf ist verdrahtet und
> kompiliert. Der eigentliche Sprung ist per `SHIM_DO_JUMP` (Default **0**)
> abgeschaltet — ohne die noch fehlenden Teile (siehe unten) würde der Kern
> direkt nach `earlycon` hängen.

## Warum ein Shim?
Der P4 bootet aus dem ROM in Espressifs 2nd-stage-Bootloader und erwartet ein
App-Image im **ESP-Format** — kein generisches `Image`/`vmlinux`. Also kann man
Linux nicht einfach flashen und booten. Diese App ist dieses „App-Image" und
holt Linux selbst herein. Praktischerweise läuft ESP-IDF-Code auf dem P4 bereits
im **RISC-V-M-Mode** — genau das, was ein `CONFIG_RISCV_M_MODE=y`-NoMMU-Kernel
braucht (kein OpenSBI nötig).

## Ablauf
```
Flash: [factory=shim] [kernel] [dtb] [rootfs]
                         │        │
      esp_partition_read │        │  -> PSRAM
                         ▼        ▼
                   Kernel-Image  DTB   --(M-mode handoff, a0=hartid, a1=dtb)-->  Linux
```

## Dateien
- `main/boot_shim.c` — Partitionen finden, nach PSRAM kopieren, Cache-Sync, Handoff
- `main/kernel_jump.c` — der M-Mode-Sprung (IRQs aus, Fence, a0/a1, jump)
- `partitions.csv` — `factory` (Shim) + `kernel`/`dtb`/`rootfs` (Payload)
- `sdkconfig.defaults` — P4, PSRAM, 16 MB Flash, Custom-Partitionstabelle

## Was noch FEHLT (bevor der Sprung sinnvoll ist)
1. **Ladeadresse.** Ein NoMMU-RISC-V-Kernel ist **positionsabhängig** und muss an
   der physischen Basis laufen, für die er gelinkt wurde (unser QEMU-Build:
   `0x8000_0000`). Für den P4 muss der Kernel auf die **PSRAM-Basis relinkt** und
   dorthin geladen werden. Das `heap_caps_malloc()` im Shim ist nur ein
   Platzhalter-Adresse.
2. **DTB-Anpassung.** `/memory` muss den PSRAM-Bereich beschreiben, `/chosen` die
   `earlycon=`-bootargs tragen (Vorlage: `../../dts/esp32p4.dts`).
3. **Kernel-Treiber (Blocker 2/3):** SYSTIMER-Clocksource statt CLINT,
   Interrupt-Matrix-irqchip statt PLIC. Vorhanden ist bereits der
   **earlycon-Treiber** (`esp32_uart_early.c`) für das erste Lebenszeichen.

Erst wenn 1–3 stehen, `SHIM_DO_JUMP` auf 1 setzen:
```bash
idf.py build -DSHIM_DO_JUMP=1   # bzw. als Compile-Define in CMake/menuconfig
```

## Bauen & Flashen
```bash
. ~/esp/esp-idf/export.sh
cd nommu-linux/loader/esp-idf-shim
idf.py set-target esp32p4
idf.py build
idf.py -p /dev/ttyACM0 flash monitor      # flasht nur den Shim (factory)
```
Payload separat in die Partitionen flashen. Aktuelle Offsets dieser
`partitions.csv` (prüfen mit `idf.py partition-table`):

| Partition | Offset     | Größe |
|-----------|------------|-------|
| kernel    | `0x110000` | 6 MB  |
| dtb       | `0x710000` | 64 KB |
| rootfs    | `0x720000` | 4 MB  |

```bash
esptool.py -c esp32p4 -p /dev/ttyACM0 write_flash \
  0x110000 ../../kernel/linux-6.12/arch/riscv/boot/Image \
  0x710000 <dein>.dtb \
  0x720000 ../../_buildroot/output/images/rootfs.cpio
```
Ohne Payload läuft der Shim trotzdem an und meldet sauber „nothing to boot".

## Ehrliche Einordnung
Das hier bootet **kein** Linux auf dem P4 — es ist der Rahmen, der das später
ermöglicht. Verifiziert ist bisher nur: die App **baut** und der Handoff-Code ist
register-korrekt. Der scharfe Schuss braucht Punkt 1–3.
