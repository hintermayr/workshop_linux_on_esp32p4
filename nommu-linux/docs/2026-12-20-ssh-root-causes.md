# 2026-12-20 — Warum SSH über das LAN nicht ging: zwei Ursachen, beide behoben

Stand am Ende des Tages: `ssh root@192.168.30.92` (Passwort `mammut`) vom Laptop über die
FRITZ!Box-LAN-Strecke loggt sich ein, `uname -a` und `id` laufen; Mitschnitt in
`docs/logs/ssh_login_lan_2026-12-20.log`. Kernel-Build #329 ist der bereinigte Stand ohne
Diagnosecode. Dieses Dokument hält die beiden Fehlerbilder, den Weg dorthin und die Fixes
fest, so wie sie wirklich waren.

## Ausgangslage

Das Board (Waveshare ESP32-P4 Module DevKit, Chip-Revision v1.0) bootete zuverlässig bis zur
Login-Shell, holte per DHCP die Adresse .92 und antwortete auf Ping. Sobald Netzwerkverkehr
und Prozess-Erzeugung zusammenkamen (dropbear-Kind pro SSH-Verbindung, Skripte mit vielen
`exec`), "starb" das System innerhalb von Sekunden bis Minuten: keine Konsolenausgabe mehr,
keine Interrupts, nur noch ein Hardware-Reset durch den Diagnose-Watchdog.

Erschwerend: Der native USB-Serial-JTAG-Port des Boards hing an diesem Tag nicht am
Host, nur der zweite USB-C-Port mit dem CH343-Wandler an UART0. Erst die Umstellung der Kernel-Konsole auf
UART0 (`console=ttyS0,115200`, Treiber `esp32_uart.c` mit P4-Variante) machte das Board im
Netzwerkbetrieb beobachtbar.

## Ursache 1: Einfrieren der CPU an einem `ecall` (CLIC-`mret`-Typ-Mismatch)

### Beobachtung

Eine "Blackbox" im LP-SRAM (überlebt den Watchdog-Reset) und der vom ROM nach dem Reset
ausgegebene `Core0 Saved PC` zeigten in jedem Fall dasselbe Bild:

- Der letzte Trap-Eintritt in den Kernel war ein normaler Systemaufruf; der Kernel kehrte
  mit `mret` in den User-Mode zurück (Blackbox-Schritt "exit").
- Danach begann nie wieder ein Trap: ein Stub direkt an `mtvec` (im TCM bei `0x30100000`,
  also außerhalb des PSRAM-Cache-Pfads) wurde nicht mehr betreten. Auch Timer- und
  Watchdog-Interrupts kamen nicht mehr an.
- Der `Saved PC` stand immer exakt auf einem `ecall` im User-Code (busybox: `uname`,
  `prctl`, `wait4`, `read`, `ioctl`, `vfork`, `execve`, `rt_sigaction`; dropbear:
  `recvfrom`). Dass der Recorder die aktuelle PC-Adresse zeigt, wurde mit einer absichtlichen
  Kernel-Endlosschleife verifiziert (`Saved PC` == Adresse der Schleife).

Reproduzierbar machte es ein "Exec-Sturm" (`while :; do /bin/true; done` im Hintergrund):
Tod nach etwa 6 Sekunden, jedes Mal.

### Was es nicht war

- Cache-Pflege beim `exec`: weder die Aufteilung der Sync-Operationen pro Cache (wie im
  ESP-IDF) noch der Umstieg auf die ROM-Funktionen `Cache_WriteBack_Addr` /
  `Cache_Invalidate_Addr` änderten etwas. Ohne I-Cache-Invalidate startet der neue Prozess
  mit veraltetem Code (SIGILL), die Operation ist also nötig und korrekt.
- PHY, RMII, Kabel, Topologie: Ping und DHCP liefen bis zum Einfrieren.
- Ein "mil-Leck" im CLIC: ein früher eingebautes Fake-`mret` mit `mcause=0` im
  Interrupt-Handler half nicht; es lässt `mil` ohnehin unverändert (siehe unten).

### Erklärung

Der entscheidende Hinweis kam aus Zephyr (Issue #114028, Fix PR #114272, ebenfalls
ESP32-P4): Ein `mret`, dessen `mcause.interrupt`-Bit nicht dem Typ des Trap-Eintritts
entspricht, in dem sich die Hart gerade befindet, bringt den CLIC in einen Zustand, in dem
synchrone Exceptions nicht mehr zugestellt werden. Der Kern bleibt an der auslösenden
Instruktion stehen, genau unser Bild.

Unter Linux entsteht dieser Mismatch beim Kontextwechsel: Die Hart betritt den Kernel per
Timer-**Interrupt** (Task A im User-Mode), der Scheduler wechselt zu Task B, dessen
gespeicherter Trap-Rahmen ein `ecall` (**Exception**) ist. Der Rücksprung zu B schreibt
`mcause` aus B's Rahmen (Interrupt-Bit 0) und macht `mret`: Mismatch. Blockierende
Systemaufrufe (`wait4`, `read`, `recvfrom`) und frisch gestartete Prozesse (erster
Systemaufruf `uname`/`prctl`) sind genau die Tasks, zu denen aus einem Interrupt heraus
gewechselt wird. Deshalb stieg die Absturzrate mit Netzwerk-Interrupts und Prozess-Erzeugung.

### Fix

`arch/riscv/kernel/entry.S`:

- Bei jedem Trap-Eintritt aus dem User-Mode (`mstatus.MPP == 0` im gesicherten Status) wird
  Bit 31 von `mcause` in der Variablen `p4_outer_type` gemerkt.
- In `ret_from_exception` wird vor dem `mret` `mcause` neu zusammengesetzt: Rückkehr in den
  User-Mode nimmt das Interrupt-Bit aus `p4_outer_type`, Rückkehr in den Kernel das Bit aus
  dem eigenen Rahmen (ohne Kernel-Preemption ist das der aktuelle Trap). `mpil` wird immer
  auf 0 gesetzt.
- Das Fake-`mret` im CLIC-Treiber wurde entfernt. Es war selbst ein Typ-Mismatch, und ein
  `mret` mit Interrupt-Bit 0 lädt `mil` gar nicht neu.

Ergebnis unter Exec-Sturm: über 270 Sekunden und 1900 `exec`-Aufrufe ohne Absturz, vorher
Tod nach 6 Sekunden.

## Ursache 2: SSH-Banner kommt nie an (TX-Checksum-Offload des EMAC)

### Beobachtung

Nach Fix 1 lebte das Board, der TCP-Handshake zu Port 22 gelang, aber der OpenSSH-Client
meldete nach dem Timeout "Connection timed out during banner exchange". Über die neue
UART-Konsole ließ sich das dropbear-Kind untersuchen:

- Der Prozess lebte und wartete in `pselect6` (`/proc/PID/syscall` = 413).
- `/proc/net/tcp` zeigte die Verbindung als ESTABLISHED mit `tx_queue` = 0x1DA (474 Bytes:
  Banner plus KEXINIT) und steigendem Retransmit-Zähler.
- Eine Paketaufzeichnung auf dem Host (`dumpcap`, Auswertung mit `tcpdump -r -vv`) zeigte
  jedes 526-Byte-Datensegment des Boards mit falscher TCP-Prüfsumme (konstant `0xc011`,
  also die Pseudo-Header-Teilsumme ohne Hardware-Ergänzung). SYN-ACK und reine ACKs waren
  korrekt, ebenso ICMP und UDP (DHCP), deshalb fiel es vorher nicht auf.

### Fix

`drivers/net/ethernet/stmicro/stmmac/stmmac_main.c`, `stmmac_hw_init`: unter
`CONFIG_ESP32P4_NONCOHERENT` wird `priv->plat->tx_coe = 0` gesetzt. Der Netzwerkstack
berechnet die Prüfsummen in Software. Danach kommt das Banner an, der Schlüsselaustausch
läuft, der Login funktioniert.

## Nebenergebnisse

- **UART0-Login-Konsole** über den CH343: Mainline `esp32_uart.c` mit neuer Variante
  `esp,esp32p4-uart` (Baudrate und Format vom ROM übernommen, da die P4-"Sync"-Register
  ein `reg_update` verlangen; Interrupt-Matrix Quelle 31 wird im Probe auf CLIC-ID 26
  geroutet). Der 8250-Treiber musste abgeschaltet werden, weil er denselben Gerätenamen
  `ttyS0` belegt.
- Der HP-Kern kann aus dem LP-SRAM (`0x5010xxxx`) keinen Code holen (Instruction Access
  Fault), aus dem TCM/SPM (`0x30100000` bis `0x30102000`) schon.
- Das Espressif-Zähler-CSR `0x7e2` eignet sich nicht als Zwischenspeicher (läuft weiter).
- `sshdrun` leitet die Fehlerausgabe des dropbear-Kindes nach `/dev/kmsg`; `dropbear -E`
  ist im inetd-Modus nicht erlaubt.
- **23 Sekunden Leerlauf beim Boot**, gefunden beim Aufräumen: Zwischen der letzten
  Shim-Zeile ("handing off") und dem ersten Kernel-Marker lagen konstant 24 s, und ein
  Mitschnitt mit Host-Zeitstempeln (`tscap.py`) zeigte, dass die Kernel-Uhr erst dann
  startete. Ursache waren zwei Test-Strings, die der Shim direkt vor dem Sprung noch auf den
  nicht angeschlossenen USB-Serial-JTAG schrieb: pro Zeichen 2 Millionen Warteschleifen auf
  `DATA_FREE`, 115 Zeichen, macht rund 23 s. Nach dem Entfernen: Reset bis `login:` in
  22 s statt 45 s. Der Hardware-Validator (`tools/hw-validate.py`), der 30 s auf den
  Prompt wartet, läuft seitdem wieder durch (Netz PASS, SD SKIP ohne Karte).
- Für Registerblicke zur Laufzeit gibt es jetzt `/dev/mem` (`CONFIG_DEVMEM`, Bereichsprüfung
  für diesen SoC aufgehoben) und das Mini-Tool `p4mem ADDR` im Rootfs.

## Offen

- (Erledigt am selben Abend:) Zwischen dem Marker `P` und der ersten Earlycon-Zeile lagen
  konstant 3,4 s. Ursache: 17 vergessene Diagnose-Marker aus einer früheren Sitzung in
  `drivers/tty/serial/earlycon.c`, die auf den USB-Serial-JTAG schrieben, je 2 Millionen
  Spins Timeout. Entfernt; Reset bis `login:` jetzt 19 s (`boot_timing_2026-12-20b.log`).

- SD-Karte unter Linux: Der Shim fragt die Karte seit heute Abend selbst ab
  (`sdmmc_card_init()` vor der Übergabe) und meldet `SD probe: no responding card
  (ESP_ERR_TIMEOUT)`; Linux zeigt danach das bekannte `card is polling` mit den
  Takt-Wiederholungen. ESP-IDF und Linux sind sich also einig: Es antwortet keine Karte.
  Der Punkt ist physisch (Slot leer oder Karte defekt), nicht Software.
  Nachtrag 22 Uhr: Mit eingelegter Karte dasselbe Bild, und die Gegenprobe mit der
  FreeRTOS-Variante (deren SD-Pfad früher eine 7,5-GB-Karte mountete) scheitert an derselben
  Karte identisch: `sdmmc_init_ocr: send_op_cond (1) returned 0x107` (ACMD41-Timeout).
  Drei Software-Stacks, ein Befund: diese Karte antwortet in diesem Slot nicht. Karte neu
  stecken oder eine andere Karte probieren. Nach dem Neustecken unverändert. Die
  Stromversorgung ist softwareseitig korrekt gesetzt (per `p4mem` geprüft: GPIO45 Ausgang,
  Pegel 0 = ein, `GPIO_OUT1=0x00080400`, `GPIO_ENABLE1=0x00183f80`, `GPIO_IN1=0x001417c0`,
  `FUNC45_OUT_SEL=0x100`); D0–D3 und CMD liegen über Pull-ups auf 1, CLK auf 0. Was bleibt:
  Karte in einem PC-Lesegerät prüfen, Board mit gesteckter Karte stromlos machen (USB ab),
  oder die frühere Karte (`33333`, 7,5 GB) probieren.
- `lost_ticks`-Zähler des Systimers (Ticks, die durch lange Phasen mit gesperrten
  Interrupts verspätet nachgeholt werden) weiter beobachten; mit dem entfernten
  Diagnose-Heartbeat sollte er deutlich sinken.

## Nachtrag 2026-12-21: erneute Verifikation

- SSH-Login ueber LAN erneut bestaetigt (Board .92, Kernel `#334`, `P4_SSH_LOGIN_OK`).
- SD-Karte weiterhin ohne Antwort, jetzt live aus dem laufenden Kernel belegt:
  `dw_mmc 50083000.mmc` laedt sauber (Matrix-Quelle 23 -> CLIC id 24, Version 270a),
  `mmc_host mmc0: card is polling`, Busfrequenz wird bei der Init stufenweise
  heruntergetaktet (400k -> 300k -> 200k -> 100k), keine Karte antwortet.
  Kein `/dev/mmcblk0`, `/proc/partitions` zeigt nur `mtdblock0`.
- Damit stimmen drei unabhaengige Stacks (Shim-Probe, Linux `dw_mmc`, FreeRTOS SDMMC)
  weiter ueberein: keine antwortende Karte. Software-Seite erschoepft und verifiziert;
  offener Punkt ist physisch (Karte/Steckkontakt) und braucht eine Aktion am Geraet.

### Kalt-Neustart-Test 2026-12-21 (Karte gesteckt)

Board komplett stromlos gemacht (USB getrennt, ~10 s), Karte fest eingesteckt,
wieder eingeschaltet. Board kam nach ~26 s sauber hoch (SSH ok). SD-Ergebnis:
unveraendert `card is polling`, Frequenz-Stepdown 400k->300k->200k->100k ohne
Antwort, kein `/dev/mmcblk0`, `/proc/partitions` nur `mtdblock0`. Ein echter
Kalt-Power-Cycle (auch die GPIO45-Kartenversorgung war stromlos) weckt die Karte
also nicht. Damit ist der Fehler mit hoher Sicherheit die Karte selbst bzw. der
Steckkontakt, nicht der Treiber. Naechster sinnvoller Schritt: eine andere,
nachweislich funktionierende Karte (die fruehere `33333`, 7,5 GB) oder die
aktuelle Karte in einem PC-Lesegeraet pruefen.
Log: `scratchpad/sd_coldboot_2026-12-21.log`.

### 2026-12-21: zweite Karte + vollstaendige Taktanalyse + Partition-Fix

**Zweite, andere SD-Karte gesteckt -- identischer Fehler.** Neuer Kernel `#335`
gebaut und geflasht, zweite Karte eingelegt: wieder `card is polling`, Stepdown
400k->300k->200k->100k, kein `/dev/mmcblk0`. Zwei verschiedene Karten scheitern
an exakt derselben Stelle (ganz am Anfang der Init, vor jeder Partitionierung).

**Taktkette geprueft -- CIU ist korrekt 20 MHz, Takt ist NICHT die Ursache.**
ESP32-P4 SDMMC: PLL160M -> Host-Vorteiler (`HP_SYS_CLKRST.peri_clk_ctrl02`,
`sdio_ls_clk_edge_*`) -> CIU-Eingang -> dw-mshc CLKDIV -> Karten-Takt.
ESP-IDF `sdmmc_host_get_clk_dividers()` fuer `SDMMC_FREQ_DEFAULT` (20 MHz):
`host_div = 8` (160/8 = 20 MHz CIU), `card_div = 0` (Bypass). Der CIU-Eingang,
den der Shim hinterlaesst, ist also wirklich 20 MHz -- genau der Wert im Device
Tree (`sdmmc_ciu_clk` / `max-frequency`). Linux' CLKDIV (div=25 -> 400 kHz) ist
damit echt und spec-konform. Die Takt-Hypothese ist widerlegt.

**Pins identisch mit der funktionierenden FreeRTOS-Konfiguration.** Der Shim nutzt
CLK 43, CMD 44, D0-D3 39-42, PWR_EN 45 (active low), Slot 1, interne Pullups --
Byte fuer Byte dasselbe wie `esp-idf-freertos/main/storage.c`, mit dem frueher
die Karte `33333` (SDHC, 7,5 GB) gemountet wurde. Pin-Belegung ist nicht der
Unterschied.

**Sogar die ESP-IDF-eigene Probe im Shim scheitert (Timeout).** `sdmmc_card_init()`
im Shim ist derselbe geprüfte ESP-IDF-Treiber wie unter FreeRTOS. Wenn schon er
die Karte nicht initialisieren kann (vor Linux), liegt die Nicht-Antwort unterhalb
des Betriebssystems. Live-Messungen (p4mem, 2026-12-20): GPIO45 low (Power an),
CMD+D0-D3 lesen high (Pullups wirken, keine Leitung auf Masse). Takt, Pins,
Pullups, Power sind alle korrekt.

**Schlussfolgerung:** Zwei verschiedene Karten scheitern unter dem geprüften
ESP-IDF-Treiber mit exakt den Pins, die einst funktioniert haben. Das ist mit
hoher Sicherheit ein Hardware-Problem des SD-Slots (oder beide Karten defekt),
kein Software-/Portierungsfehler. Entscheidender Test fuer den Nutzer: beide
Karten in einem PC-Lesegeraet pruefen; funktionieren sie dort, aber nicht im
Board-Slot, ist der Slot beschaedigt.

**Latenter Software-Mangel gefunden und behoben (damit der Pfad komplett ist,
sobald eine Karte antwortet):** `CONFIG_MSDOS_PARTITION` und `CONFIG_EFI_PARTITION`
waren aus. Ohne sie haette der Kernel die MBR/GPT-Partitionstabelle einer normal
formatierten Karte nicht geparst -- `/dev/mmcblk0p1` waere nie erschienen. Beide
jetzt `=y` (Kernel `#335`). Dateisysteme vfat/ext2 sind aktiv, `mount`/`umount`/
`dd`/`sync` sind auf dem Board vorhanden. Es fehlen nur `fdisk`/`mkfs.vfat` am
Board -- die Karte muss also am PC FAT-formatiert sein (akzeptabel).

### 2026-12-21: GPIO-Matrix-Routing unter Linux live verifiziert (Abschluss SW)

Mit `p4mem` auf dem laufenden Kernel `#335` die GPIO-Matrix-Register der SDMMC-
Signale gelesen (GPIO-Basis 0x500E0000). Ergebnis: Routing vollstaendig korrekt.

OUT_SEL (Signal -> Pin), `FUNCn_OUT_SEL_CFG` = 0x500E0000 + 0x558 + 4n:
  Pin43 CLK = 0 (SD_CARD_CCLK), Pin44 CMD = 1 (CCMD), Pin39-42 D0-D3 = 2,3,4,5.
IN_SEL (Pin -> Signal), `FUNCy_IN_SEL_CFG` = 0x500E0000 + 0x158 + 4y, Bit7 = Matrix-En:
  CCMD(1)=0xac -> En + Pin 44; CDATA0-3(2-5)=0xa7/a8/a9/aa -> En + Pin 39/40/41/42.

Alle Signale zeigen auf die richtigen Pins, Matrix-Enable gesetzt. Ein Linux-
Pinmux-/GPIO-Matrix-Regressionsfehler ist damit ausgeschlossen. Zusammen mit
Takt (CIU 20 MHz korrekt), Power (GPIO45 low), Pullups (CMD/DAT high) und den
mit FreeRTOS identischen Pins ist JEDES software-kontrollierte Register im SD-Pfad
verifiziert korrekt. Die verbleibende Nicht-Antwort der Karte liegt ausschliesslich
in der Hardware (Slot oder beide Karten). Der einzige noch offene Schritt (mount +
read/write) ist auf eine physisch antwortende Karte angewiesen und nicht per
Software erreichbar.

### 2026-12-21: ENTSCHEIDUNG -- SD-Slot ist hardware-defekt

Beide Karten am PC-Lesegeraet geprueft: funktionsfaehig, FAT32 -- nachweislich gut.
Entscheidender Test mit dem schaerfsten verfuegbaren Stack: die volle FreeRTOS-Variante
(`esp-idf-freertos`, dasselbe Binary bis auf die UART0-Konsole, das einst `Card :
33333` SDHC 7564 MB mountete), geflasht, eine bestaetigt gute Karte fest im Slot,
Reset. Die App ruft `sd_mount()` beim Boot selbst auf:

```
E (4291) sdmmc_common: sdmmc_init_ocr: send_op_cond (1) returned 0x107
E (4291) vfs_fat_sdmmc: sdmmc_card_init failed (0x107).
E (4341) sd: mount failed: ESP_ERR_TIMEOUT
```

`ACMD41`-Timeout. Dieselbe Firmware, die diesen Slot einst zum Sprechen brachte,
bekommt von einer guten Karte in genau diesem Slot keine Antwort mehr. Kette
geschlossen: Karten gut + jedes SW-Register korrekt + historisch funktionierender
Stack scheitert => **der SD-Slot des Boards ist hardware-defekt** (Kontakt/Loetstelle/
Steckverbinder degradiert). Nicht Karten, nicht Linux-Port, nicht Shim.

**Konsequenz fuer das Projektziel:** Der SD-unter-Linux-Schritt (mount, read/write) ist
nicht mehr per Software erreichbar und auch nicht per anderer Karte -- er braucht einen
heilen Slot, also anderes/repariertes Board. Der Linux-SD-Pfad selbst ist vollstaendig
und verifiziert (Treiber, IRQ, Takt, Routing, Partition-Support `#335`), er wuerde auf
intakter Hardware sofort tragen. Logs: `scratchpad/freertos_sdtest_cardin.log`.
Danach Linux (#335 + Shim) zurueckgeflasht, SSH-Zustand wiederhergestellt.

### 2026-12-21: dritte gute Karte -- Slot-Defekt bestaetigt

Dritte Karte (7,39 GiB, FAT32, msdos-Partitionstabelle, am PC in GParted als intakt
bestaetigt) in den Slot gesteckt, frischer Boot: Shim-ESP-IDF-Probe `send_op_cond (1)
returned 0x107` / `SD probe: no responding card (ESP_ERR_TIMEOUT)`, Kernel `card is
polling` + Stepdown 400k->100k, kein `/dev/mmcblk0`. Damit scheitern DREI unabhaengige,
nachweislich gute Karten identisch -- unter ESP-IDF und Linux. Der Slot-Defekt ist
endgueltig bestaetigt; ein Zufall mehrerer defekter Karten ist ausgeschlossen.
Log: `docs/logs/sd_newcard_boot.log`.
