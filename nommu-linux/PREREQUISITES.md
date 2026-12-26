# Voraussetzungen zum Bauen und Flashen von Linux auf dem ESP32-P4

Diese Liste gilt für **Variante 3 (NoMMU-Linux, dieses Verzeichnis)**. Für
**Variante 4 (Cyberdeck, `../../linux_auf_p4`)** siehe den Abschnitt am Ende.

## Host-System

Ein Linux-Entwicklungsrechner (getestet unter Ubuntu/Debian-artig). Benötigte Pakete:

```sh
sudo apt install build-essential bison flex bc libncurses-dev \
                 python3 python3-pip python3-venv \
                 cpio rsync xz-utils gzip git device-tree-compiler
```

- `build-essential`, `bison`, `flex`, `bc` — Kernel-Build.
- `cpio`, `rsync`, `xz-utils`, `gzip` — initramfs packen.
- `device-tree-compiler` (`dtc`) — Device-Tree übersetzen (liegt auch in der
  Buildroot-Host-Toolchain, siehe unten).

## ESP-IDF (für Boot-Shim und `esptool`)

ESP-IDF **v5.4.x**, Ziel `esp32p4`, in die Shell exportiert:

```sh
. ~/esp/esp-idf/export.sh
```

Gebraucht für den Boot-Shim (`idf.py build`) und zum Flashen (`esptool`).

## RISC-V-Cross-Toolchain (uClibc, bFLT-fähig)

Die Buildroot-Toolchain `riscv32-buildroot-linux-uclibc-` (rv32imac, soft-float,
uClibc, bFLT über `elf2flt`) liegt **fertig im Baum**:

```
_buildroot/output/host/bin/riscv32-buildroot-linux-uclibc-gcc   (getestet: gcc 14.3.0)
_buildroot/output/host/bin/dtc
```

Die Build-Skripte legen dieses Verzeichnis selbst in den `PATH`. Nur falls die
Toolchain fehlt, muss sie einmalig neu gebaut werden (Buildroot-Config im Baum).

## Board-Zugriff

- Board per USB-C an `/dev/ttyACM0` (USB-Serial-JTAG). Anderer Port: als Argument
  an die Flash-Skripte übergeben.
- Der Benutzer muss den Port lesen/schreiben dürfen (Gruppe `plugdev`/`dialout`):
  ```sh
  sudo usermod -aG dialout "$USER"   # danach neu einloggen
  ```

## Die Skripte

| Skript | Zweck |
|---|---|
| `./build-all.sh` | Alle vier Artefakte bauen (initramfs, Kernel, DTB, Shim). Flasht nichts. |
| `./flash-all.sh [PORT] [--romfs\|--kernel-only]` | Artefakte an die festen Offsets flashen. |
| `./build-and-flash.sh [PORT] [--romfs\|--kernel-only]` | Beides in einem Schritt (ruft die beiden obigen auf). |

Schnellster Weg vom Quellbaum zum bootenden Board:

```sh
. ~/esp/esp-idf/export.sh
./build-and-flash.sh            # bauen + voll flashen auf /dev/ttyACM0
```

Danach serielle Konsole 115200 8N1; nach wenigen Sekunden erscheint `buildroot login:`
(root, leeres Passwort).

## Variante 4 — Cyberdeck (`linux_auf_p4`)

Dieses Fremdprojekt geht den MMU-Weg (Sv32, Hypervisor) und braucht eine **andere**
Toolchain:

- **Bootlin** `riscv32-ilp32d--musl--stable-...` (rv32ima, ABI ilp32, musl) — *nicht*
  die uClibc/rv32imac-Toolchain dieses Verzeichnisses.
- ESP-IDF **v5.3+** für die Erststufe/den Hypervisor.
- Host-Pakete wie oben plus `git`, `make`, `gcc/g++`, `m4`.

Gebaut und geflasht wird mit den **projekteigenen** Skripten/Anleitungen des Cyberdeck
(`linux_auf_p4/docs/BUILD.md`, `docs/FLASHING.md`): `idf.py build` der Erststufe,
`dtc` für `kernel/uc-sv32.dts`, `./scripts/build-rootfs.sh`, Kernel 6.6+, dann
`esptool` an feste Offsets. Dieses Buch hat Variante 4 nicht selbst gebaut; die
Angaben folgen deren Dokumentation (siehe Anhang G.4).
