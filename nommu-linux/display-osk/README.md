# On-Screen-Keyboard (OSK) für die NoMMU-Linux-Konsole — JC1060P470C

Teil von Ziel 2 (Display + Touch-Tastatur). Siehe Memory `display-console-touch-goal`.

`osk.c` = abhängigkeitsfreies On-Screen-Keyboard (nur Kernel-UAPI + libc, **kein**
X11/freetype/fontconfig), gedacht für die Framebuffer-Konsole (fbcon) auf dem
7"-1024×600-Panel mit GT911-Touch.

## Funktion
- zeichnet eine Tastatur in den unteren Teil von `/dev/fb0` (RGB565 **oder** XRGB8888),
  eingebetteter 8×8-Bitmap-Font,
- liest Touch von einem evdev-Gerät (GT911 via Mainline-`goodix`), Auto-Suche nach
  einem ABS_X-Gerät, sonst `--dev /dev/input/eventN`,
- injiziert Tastendrücke über `/dev/uinput` als virtuelle Tastatur → landen in der
  fbcon-Konsole (als wäre getippt). Kernel braucht `CONFIG_INPUT_UINPUT=y`,
- verkleinert den VT `tty1` per `TIOCSWINSZ` auf die Zeilen **über** der Tastatur
  (1024×600 → 128×20), damit Vollbild-Programme wie `top`/`vi`/`less` die Tastatur
  nicht überschreiben (eine DECSTBM-Scroll-Region allein reicht dafür nicht).

## Bauen (riscv32-nommu bFLT)
```
TC=../_buildroot/output/host/bin/riscv32-buildroot-linux-uclibc-
${TC}gcc -O2 -Wall -fPIC -o osk.bflt osk.c -Wl,-elf2flt=-r
```
Ergebnis: `osk.bflt` (~92 KB, BFLT v4 ram **gotpic**). `-fPIC` ist nötig — ohne
lief das Binary auf der HW nicht (GOT-PIC-bFLT). **Auf HW verifiziert (2026-12-26):**
Login am Panel per Touch, Autostart aus der inittab.

## Aufruf (auf dem Board)
```
osk [--fb /dev/fb0] [--dev /dev/input/eventN] [--rows-frac 45] [--delay N]
```
`--delay N` wartet N Sekunden **in osk** (reiner `sleep()`-Syscall) und retryt danach
bis zu 60 s auf `/dev/fb0` und das Touch-Gerät; nach erfolgreichem Start schreibt osk
`P4OSK running: fb+uinput+touch ok` nach `/dev/kmsg`.

### Autostart — NoMMU-Kniff (wichtig!)
osk wird **direkt von init** gestartet (`/etc/inittab`):
```
null::respawn:/usr/bin/osk --delay 30
```
**Nicht** über ein Init-Skript mit `( sleep …; nohup osk & ) &`: die BusyBox ist als bFLT
~471 KB → jeder Exec braucht einen 512-KB-Block am Stück (order-7), und unter hush ist
*jeder* Shell-Baustein (Subshell = Re-Exec `/proc/self/exe`, `sleep`, `nohup`) ein
weiterer solcher Exec. Im Boot-Allokationssturm (~26 s: udhcpc-Skript, getty×2, ifconfig)
hat das getty den Speicher gestohlen → `-12`-Lawine → Reset-Loop. osk selbst ist ~92 KB
(order-5) und lädt immer.

## Offene HW-Abhängigkeiten / Kalibrierung (am Board)
- **fbdev muss existieren** (DSI-Panel-Treiber, noch zu bauen — DW-DSI + JD9165).
- **GT911-Achsen/Range:** OSK skaliert via `EVIOCGABS` auf fb-Pixel; falls GT911
  rohe/rotierte Koordinaten liefert → Mapping/`--cal` ergänzen.
- **Protokoll:** nutzt BTN_TOUCH + ABS_X/Y bzw. ABS_MT_POSITION_X/Y (Single-Touch).
- `/dev/fb0`-mmap unter NoMMU: fbdev-Treiber muss `mmap` auf den PSRAM-Framebuffer
  erlauben (DMA-Kohärenz beachten).

## Layout
6 Reihen: Ziffern, QWERTY ×2, Zeichen+Enter+Backspace, Shift/./space/:/tab und ganz
unten die **Steuerleiste**: `Ctrl+C` (SIGINT, bricht z. B. `top` ab), `Ctrl+D` (EOF/
Logout), `Ctrl+Z` (SIGTSTP), `Esc`, `up`/`dn` (Shell-History). Kombinationen laufen
über das `mod`-Feld im Key-Struct: der Modifier wird als eigener uinput-Frame vor der
Taste gedrückt und danach gelöst; der VT-Keyboard-Treiber macht daraus `^C` usw.
Erweiterbar im `row*[]`-Array in `osk.c` (Label + KEY_-Code + Shift-Code +
Breiteneinheiten + Modifier).
