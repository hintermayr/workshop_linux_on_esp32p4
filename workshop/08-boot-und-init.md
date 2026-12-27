# Lektion 8 — Booten und init: wie das System hochkommt

## Lernziele

- Die Bootkette vom Einschalten bis zur Shell verstehen.
- `init` als ersten Prozess und seine Steuerdatei `/etc/inittab` kennen.
- Verstehen, wie `getty` den Login bereitstellt und wie Dienste starten.
- Nachvollziehen, wie die Bildschirmtastatur beim Boot gestartet wird.

## Die Kette vom Strom zur Shell

Wenn du das Board einschaltest, passiert grob Folgendes:

1. Das **ROM** des ESP32-P4 startet und lädt aus dem Flash einen kleinen
   Vorlader (bei diesem Projekt einen ESP-IDF-„Boot-Shim").
2. Der **Boot-Shim** richtet die Hardware so weit ein, dass Linux starten kann,
   und springt in den **Kernel**.
3. Der **Kernel** initialisiert sich, bindet seine Treiber ein, packt das
   mitgelieferte Dateisystem (das *initramfs*) aus und startet als allerersten
   Prozess das Programm `/sbin/init` — mit der PID 1.
4. **`init`** liest seine Steuerdatei `/etc/inittab` und bringt darüber das
   restliche System hoch: Dienste, Login-Prompts, die Bildschirmtastatur.

Die ersten drei Schritte sind das eigentliche Kunststück dieses Projekts und
füllen das halbe Buch. Für den Linux-Alltag zählt vor allem Schritt 4 — und den
kannst du dir hier komplett ansehen, weil das System so klein ist.

Die Kernel-Seite des Boots liest du jederzeit nach:

```sh
dmesg | head -40
```

Ganz oben steht die `Linux version`-Zeile, dann das Einrichten von Speicher,
Timer und Treibern.

## init und inittab

`init` ist der Urahn aller Prozesse. Stirbt er, steht das System. Seine
Steuerdatei ist `/etc/inittab`:

```sh
cat /etc/inittab
```

Jede aktive Zeile hat die Form:

```
<id>:<runlevel>:<aktion>:<programm>
```

Die wichtigsten **Aktionen** von BusyBox-`init`:

- `sysinit` — einmal ganz am Anfang ausführen (z. B. `/proc` mounten).
- `respawn` — starten und **neu starten**, sobald das Programm endet. So bleiben
  Login-Prompts dauerhaft verfügbar.
- `wait` — starten und warten, bis es fertig ist.
- `shutdown` — beim Herunterfahren ausführen.

> **Mythos Runlevel:** Das Runlevel-Feld steht zwar in jeder Zeile, aber
> BusyBox-`init` ignoriert es. Die aus großen Distributionen bekannten
> Runlevels gibt es hier nicht.

In der `inittab` dieses Boards findest du unter anderem diese Zeilen (sinngemäß):

```
::sysinit:/etc/init.d/rcS
console::respawn:/sbin/getty -L console 0 vt100
tty1::respawn:/sbin/getty -L tty1 0 linux
null::respawn:/usr/bin/osk --delay 30
```

- `rcS` startet alle Dienst-Skripte (gleich mehr).
- Das erste `getty` bietet den Login auf der **seriellen Konsole** an.
- Das zweite `getty` bietet denselben Login auf **`tty1`**, also dem Panel.
- Die letzte Zeile startet die Bildschirmtastatur `osk`.

## getty und der Login

`getty` ist das Programm, das auf einer Leitung oder einem Bildschirm den
`login:`-Prompt anzeigt, deinen Namen entgegennimmt und dann `login` aufruft,
das das Passwort prüft. Weil es per `respawn` läuft, erscheint nach dem Abmelden
sofort wieder ein frischer Prompt. Genau deshalb siehst du nach `exit` oder
Strg-D wieder `login:`.

## Dienste: /etc/init.d

Das `sysinit`-Skript `rcS` führt der Reihe nach alle Start-Skripte in
`/etc/init.d/` aus, deren Name mit `S` und einer Nummer beginnt. Die Nummer
bestimmt die Reihenfolge:

```sh
ls /etc/init.d/
```

Auf diesem Board:

- `S11modules` — lädt Kernel-Module (falls vorhanden).
- `S12wifi` — startet den WLAN-Client über den ESP32-C6.
- `S15seedrng` — füttert den Zufallszahlengenerator.
- `S40network` — bringt die Netzwerkschnittstellen hoch und holt per DHCP eine
  Adresse (Lektion 9).

Sieh dir ein solches Skript an — es ist nur ein Shell-Skript, das du komplett
lesen kannst:

```sh
cat /etc/init.d/S40network
```

Das ist der ganze Zauber: Dienste sind hier keine Blackbox, sondern
nachvollziehbare Textdateien. Wer sie liest, versteht, was beim Boot geschieht.

## Warum osk nicht als Skript startet

Eine lehrreiche Feinheit: Die Bildschirmtastatur wird **direkt** von `init`
gestartet (die `osk`-Zeile oben), nicht aus einem Shell-Skript heraus. Der Grund
ist die MMU-lose Enge. Jeder Shell-Befehl — auch ein `sleep` oder ein `&` im
Hintergrund — ist ein eigener Programmstart, und jeder Start braucht einen großen
zusammenhängenden Speicherblock. Während des Boot-Ansturms sind die aber knapp.
Ein Skript, das `osk` „nebenbei" startet, brachte das Board zum Absturz. Die
Lösung war, `osk` direkt von `init` starten zu lassen und die Verzögerung ins
Programm selbst zu legen. Die ausführliche Geschichte steht im Buch — sie ist ein
gutes Beispiel dafür, dass auf kleinen Systemen Selbstverständliches plötzlich
teuer wird.

## Übungen

**Übung 8.1** — Welcher Prozess hat die PID 1, und welche Datei steuert ihn?

<details><summary>Lösung</summary>

```sh
cat /proc/1/comm
cat /etc/inittab
```

PID 1 ist `init`, gesteuert durch `/etc/inittab`.
</details>

**Übung 8.2** — Zähle, wie viele Start-Dienste (`S…`-Skripte) das System hat.

<details><summary>Lösung</summary>

```sh
ls /etc/init.d/ | grep '^S' | wc -l
```
</details>

**Übung 8.3** — Finde in der `inittab` die Zeile, die den Login auf dem Panel
(`tty1`) bereitstellt.

<details><summary>Lösung</summary>

```sh
grep tty1 /etc/inittab
```

Die Zeile mit `getty -L tty1`.
</details>

**Übung 8.4** — Lies das Netzwerk-Startskript und finde heraus, welches Programm
darin die IP-Adresse per DHCP holt.

<details><summary>Lösung</summary>

```sh
cat /etc/init.d/S40network
grep -n udhcpc /etc/init.d/S40network
```

`udhcpc` ist der DHCP-Client (Lektion 9).
</details>

**Übung 8.5** — Woran erkennt man in der `inittab`, dass ein Login-Prompt nach
dem Abmelden automatisch wiederkommt?

<details><summary>Lösung</summary>

An der Aktion `respawn`: `init` startet das `getty` immer wieder neu, sobald es
endet. Darum erscheint nach `exit` sofort ein neuer `login:`-Prompt.
</details>

---

Weiter mit [Lektion 9 — Netzwerk](09-netzwerk.md).
