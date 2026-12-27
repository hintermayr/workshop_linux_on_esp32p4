# Lektion 6 — Der Kernel spricht: /proc und /sys

## Lernziele

- Verstehen, dass `/proc` und `/sys` keine echten Dateien sind, sondern Fenster
  in den Kernel.
- Den Zustand des Systems auslesen: CPU, Speicher, Prozesse.
- Kernel-Meldungen lesen mit `dmesg`.

## Dateien, die es gar nicht gibt

Unter `/proc` und `/sys` liegen keine Daten auf einem Datenträger. Es sind
**virtuelle Dateisysteme**: Jedes Mal, wenn du eine dieser „Dateien" liest,
fragt der Kernel seinen aktuellen Zustand ab und gibt ihn als Text zurück. Das
ist die Unix-Idee in Reinform — *alles ist eine Datei*, sogar der Kernel selbst.

Das macht den Kernel erstaunlich leicht zugänglich: Statt spezieller Programme
genügen `cat` und `ls`.

## /proc: Prozesse und Systemzustand

Der Name kommt von „process", aber es steht viel mehr darin.

**Die CPU:**

```sh
cat /proc/cpuinfo
```

Du siehst die Rechenkerne dieses Boards — zwei RISC-V-Kerne (`rv32`), die
Architektur des ESP32-P4.

**Der Speicher:**

```sh
cat /proc/meminfo
free
```

`/proc/meminfo` ist die rohe Quelle, `free` bereitet dasselbe lesbar auf. Achte
auf die Gesamtgröße — dieses Board hat nur gut 20 MB nutzbaren RAM. Daher kommt
auch die MMU-lose Enge aus Lektion 0: Wenn der freie Speicher zerstückelt ist,
findet ein großer Programmstart keinen zusammenhängenden Block. Das siehst du im
Detail unter:

```sh
cat /proc/buddyinfo
```

Jede Spalte zählt freie Blöcke einer Größe (ganz links die kleinsten). Stehen
rechts nur Nullen, gibt es keine großen zusammenhängenden Blöcke mehr — und genau
dann scheitert ein großer `exec` mit `errno -12`.

**Laufzeit, Last, Kernel-Version:**

```sh
cat /proc/uptime
cat /proc/loadavg
cat /proc/version
```

**Jeder Prozess als Verzeichnis:** Unter `/proc/PID/` liegt alles über einen
Prozess. Nimm deine eigene Shell — ihre PID steht in der Variablen `$$`:

```sh
echo $$
ls /proc/$$/
cat /proc/$$/status
cat /proc/$$/cmdline; echo
```

- `status` fasst Zustand, Speicher und Benutzer zusammen.
- `cmdline` enthält die Befehlszeile, mit der der Prozess gestartet wurde (die
  Teile sind durch Nullbytes getrennt, daher das angehängte `echo` für die neue
  Zeile).

## /sys: die Geräte und Treiber

`/sys` bildet die Hardware und die Treiber als Baum ab. Für dieses Board
besonders schön zu sehen ist der Bildschirm:

```sh
ls /sys/class/graphics/
cat /sys/class/graphics/fb0/name
cat /sys/class/graphics/fb0/virtual_size
```

`fb0` ist der Framebuffer, also das DSI-Panel. Der Name `esp32p4dsi` und die
Größe `1024,600` kommen direkt aus dem Treiber, den dieses Projekt geschrieben
hat.

Auch die Netzwerkkarten stehen hier:

```sh
ls /sys/class/net/
cat /sys/class/net/eth0/address
cat /sys/class/net/eth0/operstate
```

`address` ist die MAC-Adresse, `operstate` sagt `up` oder `down`.

Viele `/sys`-Dateien sind sogar **schreibbar** und steuern dann die Hardware —
aber Vorsicht, das greift direkt ein. Für den Workshop bleiben wir beim Lesen.

## Kernel-Meldungen: dmesg

Beim Booten und im Betrieb schreibt der Kernel Meldungen in einen Ringpuffer.
`dmesg` gibt ihn aus:

```sh
dmesg | less
```

Das ist die erste Anlaufstelle bei jedem Hardware-Problem. Suche gezielt:

```sh
dmesg | grep -i dsi
dmesg | grep -i eth
dmesg | grep -i gt911
```

So findest du die Zeilen des Display-Treibers, des Ethernet-Treibers und des
Touch-Treibers — jeweils mit Zeitstempel in Sekunden seit dem Start.

Es gibt auch den umgekehrten Weg: Du kannst selbst in den Kernel-Ringpuffer
schreiben, über die Gerätedatei `/dev/kmsg`:

```sh
echo "Hallo aus dem Workshop" > /dev/kmsg
dmesg | tail -1
```

Das ist mehr als eine Spielerei: In einem Init-Skript ist `echo … > /dev/kmsg`
oft der einzige verlässliche Weg, eine Meldung loszuwerden, wenn die normale
Konsole noch nicht bereit ist. Dieses Projekt nutzt genau das — die
Bildschirmtastatur meldet ihren Start mit einer kmsg-Zeile.

## Übungen

**Übung 6.1** — Wie viele Rechenkerne hat der ESP32-P4, und wie findest du das aus
`/proc` heraus?

<details><summary>Lösung</summary>

```sh
grep -c processor /proc/cpuinfo
```

Zählt die `processor`-Zeilen in `/proc/cpuinfo` — Ergebnis: 2.
</details>

**Übung 6.2** — Wie viel Speicher ist insgesamt vorhanden und wie viel gerade
frei? Nenne beide Werte.

<details><summary>Lösung</summary>

```sh
free
```

Die Zeile `Mem:` zeigt `total` und `free`. Alternativ `grep -i memtotal
/proc/meminfo` und `grep -i memfree /proc/meminfo`.
</details>

**Übung 6.3** — Gib den Namen und die Auflösung des Panels aus, ohne irgendein
Grafikprogramm zu benutzen.

<details><summary>Lösung</summary>

```sh
cat /sys/class/graphics/fb0/name /sys/class/graphics/fb0/virtual_size
```
</details>

**Übung 6.4** — Finde heraus, mit welcher Befehlszeile deine eigene Shell
gestartet wurde.

<details><summary>Lösung</summary>

```sh
cat /proc/$$/cmdline; echo
```

`$$` ist die PID der aktuellen Shell.
</details>

**Übung 6.5** — Schreibe deinen Namen in den Kernel-Ringpuffer und hole ihn mit
`dmesg` wieder heraus.

<details><summary>Lösung</summary>

```sh
echo "hier war <dein Name>" > /dev/kmsg
dmesg | tail -1
```
</details>

---

Weiter mit [Lektion 7 — Geräte und /dev](07-geraete.md).
