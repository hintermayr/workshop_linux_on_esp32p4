# Workshop: Linux auf einem ESP32-P4

Code zum Buch **„Linux auf einem ESP32P4 mit Mammut"** /
**„Linux on an ESP32P4 with Mammut"** von Martin Hintermayr. Das Buch selbst
ist nicht Teil dieses Repositories; hier liegt ausschließlich der Code, der
darin beschrieben wird.

Der ESP32-P4 hat **keine MMU**. Dieses Repository enthält, was trotzdem geht:
ein echtes NoMMU-Linux 6.12 (RV32, uClibc-ng, BusyBox), das auf dem Board bis
zur Shell bootet, Ethernet und WLAN (über den ESP32-C6) hat, SSH spricht und
seine Konsole auf einem 7"-MIPI-DSI-Panel zeigt, bedienbar über eine
Touch-Bildschirmtastatur. Daneben drei Vergleichsvarianten: ESP-IDF/FreeRTOS,
Apache NuttX und MicroPython.

Wer Linux an diesem Board von Grund auf lernen will, beginnt im
[`workshop/`](workshop/): zehn Lektionen mit Übungen, von der Shell bis zu
eigenen Skripten.

## Inhalt

| Ordner | Was |
|---|---|
| [`workshop/`](workshop/) | Linux-Grundlagen-Workshop: 10 Lektionen mit Übungen, nutzt das Board als Lernumgebung |
| [`nommu-linux/`](nommu-linux/) | Variante „natives NoMMU-Linux": eigener Code, Konfigurationen, Patches |
| `nommu-linux/upstream-patches/` | Patches gegen Linux 6.12, Buildroot 2026.02.3 und esp-hosted-mcu + die passenden `.config`-Dateien ([Anleitung](nommu-linux/upstream-patches/README.md)) |
| `nommu-linux/kernel/` | Portierungsnotizen, QEMU-Config |
| `nommu-linux/dts/` | Device Trees (`esp32p4-boot.dts` ist der aktive) |
| `nommu-linux/loader/esp-idf-shim/` | Der Boot-Shim (ESP-IDF-App), der den Kernel im M-Mode startet |
| `nommu-linux/initramfs/` | `rootfs_staging/` (etc/, inittab, init.d, udhcpc-Skript), `rebuild-initramfs.sh`, getrimmte BusyBox-Config |
| `nommu-linux/display-osk/` | Die Bildschirmtastatur `osk.c` (fbdev + evdev + uinput, bFLT) |
| `nommu-linux/c6-firmware/`, `c6-ota-flasher/`, `wifi-client/` | WLAN über den ESP32-C6 (esp-hosted): Flash-Weg, OTA-Flasher, Client |
| `nommu-linux/docs/` | Technische Arbeitsnotizen (Root-Cause-Analysen, Porting-Pläne) |
| `nommu-linux/scripts/`, `tools/`, `*.sh` | Build-/Flash-/Diagnose-Skripte; `tools/export-repo.sh` erzeugt dieses Repository aus dem Arbeitsbaum |
| [`esp-idf-freertos/`](esp-idf-freertos/) | Variante 1: ESP-IDF + FreeRTOS „Mini-OS" mit Shell |
| [`nuttx-os/`](nuttx-os/) | Variante 2: Apache NuttX (`nsh`), Board-Patches unter `upstream-patches/` |
| [`micropython-src/`](micropython-src/) | Variante 4: MicroPython, Demo + Patch |
| [`ssh-build/`](ssh-build/) | Dropbear-SSH für NoMMU (Patch gegen 2022.83) + kleine Hilfsprogramme |

Nicht enthalten: Buch und Buchquellen, Upstream-Quellbäume (Linux, Buildroot,
esp-hosted, NuttX, MicroPython, Dropbear), Build-Ausgaben, Binaries, Logs.
Die Upstream-Bäume entstehen aus den Patches und Konfigurationen hier.

## Linux nachbauen (Kurzfassung)

Die ausführliche Schritt-für-Schritt-Fassung steht im Buch. Grob:

1. **Toolchain + Userland** mit Buildroot 2026.02.3: Clone, `.config` aus
   `nommu-linux/upstream-patches/buildroot-2026.02.3.config` übernehmen, Patch
   anwenden (getrimmte BusyBox), `make`. Externer Tree: `nommu-linux/buildroot_ext/`.
2. **Kernel**: `linux-6.12.tar.xz` entpacken, `linux-6.12-esp32p4.patch` anwenden,
   `.config` aus `linux-6.12-esp32p4.config`, `make ARCH=riscv CROSS_COMPILE=riscv32-buildroot-linux-uclibc- Image`.
   Das initramfs wird aus `nommu-linux/initramfs/rootfs_staging/` eingebettet
   (`rebuild-initramfs.sh`).
3. **Boot-Shim**: `nommu-linux/loader/esp-idf-shim/` mit ESP-IDF 5.5 bauen.
4. **Flashen**: `nommu-linux/flash-all.sh` (Shim, Kernel-Image, DTB), danach
   das Board **kalt** starten (USB ziehen), weil die DSI-PLL nur nach echtem
   Stromausfall sauber rastet.
5. **WLAN**: ESP32-C6 mit esp-hosted-Firmware flashen (`nommu-linux/c6-firmware/`),
   Patch `esp-hosted-mcu.patch`. SSID und Passwort sind dort als
   `<WLAN-PASSWORT>`-Platzhalter eingetragen.

Konsole: USB-Serial-JTAG (`/dev/ttyACM0`, 115200), Login `root`.

## Hardware

Guition JC1060P470C (ESP32-P4, 32 MB PSRAM, 16 MB Flash, ESP32-C6 für WLAN,
7"-MIPI-DSI-Panel JD9165 1024×600 mit GT911-Touch). Pin- und Registerdetails
stehen in den Treibern und in `nommu-linux/docs/`.

## Lizenz und Autor

© Martin Hintermayr, mammut@mnet-online.de.

Der gesamte eigene Code in diesem Repository (Kernel-Patches, Treiber,
Boot-Shim, Bildschirmtastatur, Skripte, Konfigurationen) steht unter der
**GNU General Public License, Version 2** (siehe [`LICENSE`](LICENSE)),
derselben Lizenz wie der Linux-Kernel. Patches gegen andere Projekte
(Buildroot, esp-hosted, NuttX, MicroPython, Dropbear) folgen zusätzlich der
Lizenz des jeweiligen Projekts.

---

*English:* code companion to the book „Linux on an ESP32P4 with Mammut". The
book itself is not part of this repository. It contains the patches,
configurations and scripts needed to reproduce a NoMMU Linux 6.12 on the
ESP32-P4, plus the FreeRTOS, NuttX and MicroPython comparison variants.
Upstream trees are not vendored; apply the patches in
`nommu-linux/upstream-patches/`. Licensed under GPL-2.0.
