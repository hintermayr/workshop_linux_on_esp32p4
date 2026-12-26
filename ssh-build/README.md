# SSH auf NoMMU-Linux (ESP32-P4) — reproduzierbar

Vollständiger, verifizierter Weg, dropbear-SSH auf die NoMMU-Linux-Variante (Variante 3)
zu bringen. Board: Waveshare ESP32-P4 Module DevKit.

## Warum es nicht trivial ist
NoMMU-Linux hat **kein `fork()`** (uClibc definiert es nicht). dropbears Standalone-Modus
(`main_noinetd`) braucht `fork()` → Build bricht ab mit
`svr-main.c: Implizite Deklaration der Funktion »fork«`. Lösung: dropbear im **inetd-Modus**
bauen (ein bereits verbundener Socket auf stdin/stdout, eine Sitzung) und das
Lauschen/Annehmen einem winzigen Super-Server `sshdrun` überlassen, der `vfork()`+`exec`
statt `fork()` nutzt.

## Toolchain
```sh
TC=../nommu-linux/_buildroot/output/host
export PATH="$TC/bin:$PATH"
FLTHDR="$TC/riscv32-buildroot-linux-uclibc/bin/flthdr"
```

## 1. dropbear bauen (inetd-only)
Quelle: `dropbear-2022.83/` (von https://mirror.dropbear.nl/mirror/releases/).
```sh
cd dropbear-2022.83
./configure --host=riscv32-buildroot-linux-uclibc \
  --disable-zlib --disable-lastlog --disable-utmp --disable-wtmp \
  --disable-loginfunc \
  CC=riscv32-buildroot-linux-uclibc-gcc
# WICHTIG: NICHT --disable-syslog (siehe Kniff 2)!
```
`localoptions.h` (liegt bereits im Baum) erzwingt inetd-only:
```c
#define NON_INETD_MODE 0   /* entfernt den fork()-Pfad */
#define INETD_MODE     1
#define DROPBEAR_CLIENT 0
```
Bauen, mit Load-to-Ram (`-r`) und großem Stack für die Krypto:
```sh
make PROGRAMS="dropbear dropbearkey" MULTI=0 LDFLAGS='-Wl,-elf2flt=-r'
$FLTHDR -s 262144 dropbear       # dropbear ~400 KB, Flags 0x3
$FLTHDR -s 262144 dropbearkey    # ~217 KB, Flags 0x3
$FLTHDR dropbear | grep -E "Flags|Stack"   # -> 0x3 (Load-to-Ram Has-PIC-GOT)
```

### Kniff 1 — Load-to-Ram (gilt für JEDES handgebaute bFLT)
Ohne das `-r`-Flag hat das bFLT Flags `0x2`; der Lader reloziert dann die GOT nicht →
Store über un-relozierten Zeiger → `store access fault` (cause 0x7) beim Start. Mit `-r`
(oder `flthdr -r`) wird es `0x3` und läuft.

### Kniff 2 — inetd-Modus braucht syslog
`--disable-syslog` setzt in `config.h` `#define DISABLE_SYSLOG 1` → `usingsyslog=0` →
dropbear beendet sich im inetd-Modus sofort:
`Early exit: Dropbear inetd mode is incompatible with debug -v or non-syslog`.
Fix: in `config.h` die Zeile `#define DISABLE_SYSLOG 1` entfernen/auskommentieren,
`rm svr-runopts.o svr-main.o dropbear`, neu bauen. Ohne laufenden syslogd gehen die
`syslog()`-Aufrufe schlicht ins Leere.

## 2. Super-Server sshdrun (eigener Code)
Quelle: `src/sshdrun.c`. Baut auf: listen :22 → accept → `vfork`+`exec /usr/sbin/dropbear -i`.
```sh
riscv32-buildroot-linux-uclibc-gcc -fPIC -Os -Wl,-elf2flt="-r -s65536" \
  -o sshdrun src/sshdrun.c
$FLTHDR sshdrun | grep Flags     # -> 0x3
```

## 3. Rootfs-Integration (in ../nommu-linux/initramfs/rootfs_staging)
- `usr/sbin/dropbear`, `usr/sbin/dropbearkey`, `usr/sbin/sshdrun`
- `usr/sbin/p4seedrng` — crng-Seeder (siehe Kniff 4), zwingend
- `usr/sbin/sshprobe` — optionaler On-Board-Loopback-Banner-Selbsttest
- `etc/init.d/S15seedrng` — ruft `p4seedrng` als erstes auf (vor Netz & SSH)
- `etc/init.d/S16ssh` — bringt lo hoch, erzeugt Hostkey, startet sshdrun, testet den Banner
- `etc/init.d/S60dropbear` — Fallback: startet sshdrun, falls nicht schon laufend
- `etc/dropbear/` — Verzeichnis für den Hostkey (ramfs, pro Boot neu)
- `etc/shadow` — Root-Passwort setzen (siehe Kniff 3)

### Kniff 4 — ohne Entropie kein Banner (der eigentliche „SSH hängt"-Grund)
Der M-Mode-NoMMU-Kernel hat keinen HW-RNG (`# CONFIG_HW_RANDOM is not set`), keinen
Bootloader-Seed und keine verlässliche frühe Entropie → der crng erreicht **nie**
„init done", und `getrandom(2)` mit `flags=0` **blockiert endlos**. dropbear/dropbearkey
ziehen ihren PRNG-Seed in `seedrandom()` genau über dieses blockierende `getrandom()`,
und zwar **vor** dem SSH-Banner (`main_inetd()` → `seedrandom()` → `svr_session()` →
`send_session_identification()`). Folge: TCP steht, aber es kommt **kein Byte** →
`ssh` meldet „timed out during banner exchange". (Es ist NICHT Reverse-DNS: `DO_HOST_LOOKUP`
ist default 0.) Boot-Sonde: `crng=NOT-READY(EAGAIN)`, `entropy_avail=0`.

Fix: ein winziges eigenes Boot-Tool `p4seedrng` (`src/seedrng.c`) sammelt echten
Timing-Jitter (`CLOCK_MONOTONIC`-Deltas) und speist ihn per `ioctl(fd, RNDADDENTROPY, …)`
auf `/dev/random` **mit Gutschrift** ein → crng kippt sofort auf „init done":
```
seedrng: start entropy_avail=0 crng=NOT-READY(EAGAIN)
random: crng init done
seedrng: after RNDADDENTROPY entropy_avail=256 crng=READY
```
Läuft als `S15seedrng` vor allem anderen. Ehrlich: der Seed ist echte, aber bescheidene
Entropie — für ein Lern-Board ok, kein Ersatz für einen HW-RNG bei produktiven Schlüsseln.
```sh
riscv32-buildroot-linux-uclibc-gcc -fPIC -Os -Wl,-elf2flt="-r -s65536" -o src/seedrng src/seedrng.c
$FLTHDR src/seedrng | grep Flags    # -> 0x3
# ACHTUNG: usr/sbin/seedrng ist ein busybox-Applet-Symlink -> Tool p4seedrng nennen,
# NICHT per cp auf den seedrng-Symlink schreiben (ueberschreibt sonst bin/busybox!).
```

### Kniff 3 — Passwort-Hash muss SHA sein, NICHT MD5
Die uClibc dieses Targets hat `SHA256/SHA512_CRYPT_IMPL`, **kein MD5-crypt**. Ein
`$1$`-Hash (`openssl passwd -1`) lässt sich am Board NIE verifizieren → korrekter Login
wird abgewiesen (sieht aus wie „SSH geht nicht"). Richtig:
```sh
openssl passwd -6 mammut     # -> $6$...  (SHA-512, von der uClibc unterstuetzt)
# diesen Hash als Feld 2 der root-Zeile in etc/shadow
```

## 4. Bauen, flashen, einloggen
```sh
cd ../nommu-linux/initramfs && bash rebuild-initramfs.sh
cd ../kernel/linux-6.12 && make ARCH=riscv CROSS_COMPILE=riscv32-buildroot-linux-uclibc- -j"$(nproc)" Image
cd ../.. && bash flash-all.sh --kernel-only /dev/ttyACM0
# von einem Rechner mit Netzzugang zum Board:
ssh -o StrictHostKeyChecking=no root@<board-ip>    # Passwort: mammut
```

## Verifizierter Stand (2026-12-19)
Gebaut, geflasht, Board-seitig **end-to-end bewiesen** (On-Board-Loopback, im frühen
Boot-Log erfasst):
```
seedrng: after RNDADDENTROPY entropy_avail=256 crng=READY
Public key portion is:
S16ssh: dropbearkey rc=0
sshprobe: BANNER OK (127 bytes): SSH-2.0-dropbear_2022.83
```
Also: crng-Seeding klappt → dropbearkey erzeugt den Hostkey ohne Hänger → dropbear
sendet über eine echte TCP-Verbindung den SSH-Banner. Passwort-Auth aktiv, SHA-512-Hash.
Der **finale interaktive Login über das LAN** steht als Mitschnitt noch aus — kein
Board-/SSH-Defekt, sondern die zeitweise Unerreichbarkeit des Boards über den
doppelt vernetzten Entwicklungs-Host/Switch (`webd` lieferte am selben Aufbau HTTP 200).
Login von einem Rechner mit stabilem Link: `ssh -o StrictHostKeyChecking=no root@<board-ip>`,
Passwort `mammut`.

## Verifizierter Stand (2026-12-20) — Login über das LAN

`ssh root@192.168.30.92` vom Laptop über die FRITZ!Box-Strecke funktioniert (zweimal mit
`ssh_login.py` verifiziert, Marker `P4_SSH_LOGIN_OK`; Mitschnitt in
`../nommu-linux/docs/logs/ssh_login_lan_2026-12-20.log`). Dafür waren zwei Kernel-Fixes
außerhalb von dropbear nötig, ausführlich in
`../nommu-linux/docs/2026-12-20-ssh-root-causes.md`:

### Kniff 5 — TCP-Daten kommen nie an: TX-Checksum-Offload des EMAC abschalten
Der P4-EMAC meldet "TX Checksum insertion supported", fügt die TCP-Prüfsumme in
Datensegmenten aber nicht ein (Capture: jedes 526-Byte-Segment `cksum incorrect`, SYN-ACK
und ACKs korrekt). Das Banner liegt dann ewig in `tx_queue` und wird retransmittiert.
Fix: `priv->plat->tx_coe = 0` in `stmmac_hw_init` (unter `CONFIG_ESP32P4_NONCOHERENT`).

### Kniff 6 — Board friert an einem User-`ecall` ein: CLIC-`mret`-Typ beim Kontextwechsel
Ein `mret`, dessen `mcause.interrupt`-Bit nicht zum Eintrittstyp des aktuellen Traps
passt, legt die Exception-Zustellung lahm (Zephyr PR #114272). Unter Linux passiert das,
wenn aus einem Timer-Interrupt heraus zu einem Task gewechselt wird, dessen Rahmen ein
`ecall` ist. Fix: `p4_outer_type` in `entry.S` (siehe Doku oben).

### sshdrun-Änderung
Das Kind bekommt stderr auf `/dev/kmsg` (statt auf den Socket), damit dropbear-Meldungen im
Kernel-Log landen. `dropbear -E` ist im inetd-Modus NICHT erlaubt ("Early exit: Dropbear
inetd mode is incompatible with debug -v or non-syslog").

### Debug-Werkzeuge, die den Durchbruch brachten
- UART0-Konsole (`console=ttyS0,115200`, CH343 an /dev/ttyACM0) statt der nicht
  angeschlossenen USB-Serial-JTAG-Konsole.
- `/proc/PID/syscall` (CONFIG_HAVE_ARCH_TRACEHOOK) und `/proc/net/tcp` (`tx_queue`,
  Retransmits) auf dem Board.
- `dumpcap` (hat `cap_net_raw`) + `tcpdump -r datei -vv` auf dem Host für die Prüfsummen.

### Werkzeug p4mem (2026-12-20)
`src/p4mem.c` — liest/schreibt 32-Bit-Register über `/dev/mem` (Kernel: `CONFIG_DEVMEM=y`,
Bereichsprüfung in `drivers/char/mem.c` unter `CONFIG_ESP32P4_NONCOHERENT` aufgehoben, weil
MMIO oberhalb von `high_memory` liegt). Nur Hex-Adressen. Bauen wie sshdrun
(`-Wl,-elf2flt="-r -s16384"`), liegt in `rootfs_staging/usr/sbin/p4mem`.
Hintergrund: busybox hat weder `od`, `hexdump`, `xxd` noch `devmem`, und `micropython`
stürzt auf dem Board mit Segfault ab.
