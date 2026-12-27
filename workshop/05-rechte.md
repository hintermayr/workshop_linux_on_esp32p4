# Lektion 5 — Benutzer, Rechte, Eigentümer

## Lernziele

- Verstehen, was Benutzer und Gruppen sind und wo sie stehen.
- Die Rechte-Anzeige von `ls -l` lesen.
- Rechte mit `chmod` ändern, Eigentümer mit `chown`.
- Die Rolle von `root` und die Standardrechte neuer Dateien (`umask`) verstehen.

## Benutzer und Gruppen

Linux ist von Grund auf ein Mehrbenutzersystem. Jedes Konto hat einen Namen und
eine Nummer (die **UID**). Die Konten stehen in `/etc/passwd`:

```sh
cat /etc/passwd
```

Jede Zeile ist mit `:` in Felder geteilt:

```
root:x:0:0:root:/root:/bin/sh
```

Von links nach rechts: Benutzername, Passwort-Platzhalter (`x`), UID, GID
(Gruppennummer), Beschreibung, Heimatverzeichnis, Login-Shell.

Der Benutzer **root** hat die UID 0 und darf alles. Auf diesem Lern-Board bist du
immer root — bequem, aber auch gefährlich, weil keine Schutzschranke dich vor
Fehlern bewahrt. Auf einem echten System arbeitet man normalerweise als
eingeschränkter Benutzer und wird nur für Verwaltungsaufgaben zu root.

Wer du gerade bist:

```sh
id
whoami
```

`id` zeigt UID, GID und Gruppenmitgliedschaften; bei root steht überall `0`.

## Rechte lesen

Jede Datei gehört einem Benutzer und einer Gruppe und trägt neun Rechte-Bits.
Mach sie sichtbar:

```sh
cd /tmp
echo hallo > test.txt
ls -l test.txt
```

Die Ausgabe beginnt mit zehn Zeichen, zum Beispiel:

```
-rw-r--r--    1 root     root            6 ... test.txt
```

Das erste Zeichen ist der **Typ**:

- `-` gewöhnliche Datei
- `d` Verzeichnis
- `l` symbolischer Link
- `c` zeichenorientiertes Gerät (Lektion 7)

Die restlichen neun Zeichen sind drei Dreiergruppen, je `r` (lesen), `w`
(schreiben), `x` (ausführen):

```
 rw-   r--   r--
 ┬──   ┬──   ┬──
 │     │     └ andere (alle übrigen)
 │     └ Gruppe
 └ Eigentümer
```

Bei `test.txt`: Der Eigentümer darf lesen und schreiben (`rw-`), Gruppe und
andere nur lesen (`r--`). Niemand darf sie ausführen — vernünftig, es ist ja
nur Text.

Bei Verzeichnissen bedeutet `x` etwas anderes: die Erlaubnis, **hineinzugehen**
(`cd`) und auf Einträge zuzugreifen.

## Rechte ändern: chmod

`chmod` (*change mode*) ändert die Bits. Zwei Schreibweisen, dieselbe Wirkung.

**Symbolisch** — wer (`u`ser, `g`roup, `o`thers, `a`ll), Operation (`+`, `-`,
`=`), welches Recht (`r`, `w`, `x`):

```sh
chmod u+x test.txt
ls -l test.txt
chmod g-r test.txt
ls -l test.txt
chmod a=r test.txt
ls -l test.txt
```

**Oktal** — jede Dreiergruppe als Ziffer, wobei `r=4`, `w=2`, `x=1` addiert
werden:

| Ziffer | Rechte | Bedeutung |
|---|---|---|
| 7 | rwx | alles |
| 6 | rw- | lesen, schreiben |
| 5 | r-x | lesen, ausführen |
| 4 | r-- | nur lesen |
| 0 | --- | nichts |

```sh
chmod 644 test.txt
ls -l test.txt
chmod 600 test.txt
ls -l test.txt
```

`644` heißt: Eigentümer `rw-`, Gruppe `r--`, andere `r--` — der häufigste Wert
für Dateien. `755` (`rwxr-xr-x`) ist der typische Wert für Programme und
Verzeichnisse.

## Eine Datei ausführbar machen

Ein Skript wird erst durch das `x`-Bit zum startbaren Programm. Probiere:

```sh
cd /tmp
echo '#!/bin/sh' > hallo.sh
echo 'echo Hallo vom Skript' >> hallo.sh
./hallo.sh
```

Das scheitert noch mit „Permission denied", weil das `x`-Bit fehlt. Jetzt:

```sh
chmod +x hallo.sh
./hallo.sh
```

Nun läuft es. (Warum `./` davor nötig ist, steht in Lektion 1: Das aktuelle
Verzeichnis ist nicht in `$PATH`.)

## Eigentümer ändern: chown

`chown` setzt den Eigentümer (und optional die Gruppe nach einem `:`):

```sh
chown nobody test.txt
ls -l test.txt
chown root:root test.txt
```

Nur root darf den Eigentümer fremder Dateien ändern — ein weiterer Grund, warum
dieses Recht mächtig ist. Da du hier root bist, klappt es; auf einem normalen
System dürftest du das nicht.

## Standardrechte: umask

Welche Rechte eine **neue** Datei bekommt, bestimmt die `umask` — eine Maske, die
Rechte von den vollen `666` (Dateien) bzw. `777` (Verzeichnisse) wieder
**wegnimmt**:

```sh
umask
touch neu.txt
ls -l neu.txt
```

Steht die umask auf `022`, bekommt eine neue Datei `644` (die `2`er entfernen das
`w` bei Gruppe und anderen). Das ist der vernünftige Standard.

## Übungen

**Übung 5.1** — Lege `/tmp/geheim.txt` an und setze die Rechte so, dass nur der
Eigentümer lesen und schreiben darf, sonst niemand. Prüfe mit `ls -l`.

<details><summary>Lösung</summary>

```sh
echo inhalt > /tmp/geheim.txt
chmod 600 /tmp/geheim.txt
ls -l /tmp/geheim.txt
```

`600` = `rw-------`.
</details>

**Übung 5.2** — Schreibe ein kleines Skript `/tmp/datum.sh`, das `date` ausgibt,
mache es ausführbar und starte es.

<details><summary>Lösung</summary>

```sh
printf '#!/bin/sh\ndate\n' > /tmp/datum.sh
chmod +x /tmp/datum.sh
/tmp/datum.sh
```
</details>

**Übung 5.3** — Lies die Rechte von `/bin/busybox` ab. Darf „andere" das Programm
ausführen?

<details><summary>Lösung</summary>

```sh
ls -l /bin/busybox
```

Die dritte Dreiergruppe enthält ein `x` (typisch `rwxr-xr-x` = `755`), also ja —
sonst könnte kein normaler Benutzer die Befehle ausführen.
</details>

**Übung 5.4** — Welche UID hat root, und mit welchem Befehl findest du das
heraus, ohne `/etc/passwd` zu öffnen?

<details><summary>Lösung</summary>

```sh
id
```

Zeigt `uid=0(root)`. Die 0 ist fest für root reserviert.
</details>

**Übung 5.5** — Ändere die Rechte von `/tmp/geheim.txt` so, dass auch die Gruppe
lesen darf, in **oktaler** Schreibweise. Was ist die richtige Zahl?

<details><summary>Lösung</summary>

```sh
chmod 640 /tmp/geheim.txt
ls -l /tmp/geheim.txt
```

`640` = `rw-r-----`: Eigentümer lesen/schreiben, Gruppe nur lesen, andere nichts.
</details>

---

Weiter mit [Lektion 6 — Der Kernel spricht: /proc und /sys](06-proc-und-sys.md).
