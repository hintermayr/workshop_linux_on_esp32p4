# Boot-Shim-Konzept (ESP-IDF First-Stage)

Der ESP32-P4 bootet aus dem ROM in seinen eigenen 2nd-stage-Bootloader und
erwartet ein App-Image im ESP-Format — **kein** generisches `Image`/`vmlinux`.
Ein Linux-Kernel kann also nicht direkt geflasht und gebootet werden. Man
braucht einen kleinen **Shim als ESP-IDF-App**, der:

1. **Takt, Cache und externes PSRAM initialisiert** (das macht sonst ESP-IDF
   beim App-Start; der Shim nutzt dafür die ESP-IDF-Startup-Routinen).
2. das **Kernel-Image + Device-Tree + initramfs** aus dem Flash ins PSRAM kopiert
   (oder per XIP referenziert),
3. die **M-Mode-CSRs** passend setzt (Linux/RISC-V im M-Mode, `CONFIG_RISCV_M_MODE`),
   Interrupts aus, `a0`=hartid, `a1`=DTB-Adresse,
4. zum **Kernel-Entry im PSRAM springt** und die Kontrolle nie zurückbekommt.

## Offene Punkte
- Zweiter Core (SMP) zunächst anhalten; Single-Core booten.
- Der Kernel muss ohne SYSTIMER-/irqchip-Treiber (Blocker 2/3) ohnehin früh
  stehen bleiben — `earlycon` ist das erste realistische Lebenszeichen.
- Kein genereller Pfad: das ist Eigenentwicklung, kein fertiges Tool.

## Umsetzung
Ein baubares Shim-Gerüst liegt jetzt in [`esp-idf-shim/`](esp-idf-shim/): eine
ESP-IDF-App (Target esp32p4), die Partitionen `kernel`/`dtb`/`rootfs` ins PSRAM
kopiert und den register-korrekten M-Mode-Handoff enthält. Der scharfe Sprung
ist per `SHIM_DO_JUMP` (Default 0) abgeschaltet, bis Ladeadresse + Treiber
(Blocker 2/3) stehen. Details dort in der README.
