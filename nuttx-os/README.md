# Variante 2 — Apache NuttX (`nsh`-Shell)

NuttX ist ein POSIX-RTOS: echte Unix-artige Shell (`nsh`), VFS, Treibermodell,
POSIX-APIs — das „native Linux"-Gefühl auf voller P4-Geschwindigkeit, ganz ohne
MMU-Problem.

## Layout
```
nuttx-os/
├── nuttx/      ← Apache NuttX (geklont)
├── apps/       ← NuttX-Apps (geklont)
├── .tools/     ← lokal entpacktes kconfig-frontends (ohne sudo)
└── env.sh      ← lädt kconfig-Tools + RISC-V-Toolchain
```

## Board-Wahl
Konfiguriert ist `esp32p4-pico-wifi-wareshare:nsh` — Waveshares P4-Board in
NuttX. Für dein **Module DevKit** ist das die nächstliegende Waveshare-Config;
die P4-Silizium-Basis und die Konsole sind identisch, peripherienahe Pin-Belegung
kann abweichen. Alternativen:

- `esp32p4-function-ev-board:nsh` — Espressifs Referenzboard, am breitesten
  getestet (viele Zusatz-Configs: i2c, spi, adc, …).
- `esp32p4-tab5:nsh`, `esp32p4-tab5:lvgl_demo` — M5Stack Tab5 (Display-Demos).

Umkonfigurieren:
```bash
source env.sh
cd nuttx
make distclean
./tools/configure.sh esp32p4-function-ev-board:nsh   # z. B.
```

## Bauen
```bash
source env.sh            # einmal pro Shell: kconfig-Tools + Toolchain
cd nuttx
make -j$(nproc) CROSSDEV=riscv32-esp-elf-   # erzeugt nuttx + nuttx.bin
```
**Wichtig:** `CROSSDEV=riscv32-esp-elf-` ist nötig, weil die Config per Default
die generische `riscv64-unknown-elf-`-Toolchain erwartet, wir aber die mit
ESP-IDF gelieferte `riscv32-esp-elf-` nutzen. Ohne den Präfix bricht der Build
mit „`riscv64-unknown-elf-gcc: Kommando nicht gefunden`" ab.

## Flashen
Die Config nutzt **Simple-Boot**: Es gibt nur **eine** Datei `nuttx.bin` (kein
separater Bootloader, keine Partition-Tabelle), geflasht bei Offset **0x2000**.

Am einfachsten über das `flash`-Target (findet Offset selbst):
```bash
source ../env.sh
make flash ESPTOOL_PORT=/dev/ttyACM0 CROSSDEV=riscv32-esp-elf-
```
Oder direkt mit esptool (kommt mit ESP-IDF):
```bash
esptool.py -c esp32p4 -p /dev/ttyACM0 -b 460800 write_flash 0x2000 nuttx.bin
```
Danach Konsole, z. B. `idf.py monitor` oder `minicom -D /dev/ttyACM0 -b 115200`.

## Erste Schritte in `nsh`
```
nsh> help          # Kommandos
nsh> ls /dev       # Gerätedateien
nsh> ps            # Tasks
nsh> free          # Speicher
nsh> uname -a      # System
```

## Hinweis zu den Build-Tools
`kconfig-frontends` **und** `genromfs` wurden ohne root als `.deb` nach
`.tools/` entpackt; `env.sh` bindet sie über `PATH` + `LD_LIBRARY_PATH` ein.
Systemweit ginge alternativ `sudo apt-get install kconfig-frontends genromfs`.
