# Lektion 7 — Geräte und /dev: Dateien, die Hardware sind

## Lernziele

- Verstehen, dass Hardware in Linux als Gerätedatei erscheint.
- Zeichen- und Blockgeräte unterscheiden.
- Die nützlichen Pseudogeräte kennen: `/dev/null`, `/dev/zero`, `/dev/urandom`.
- Am echten Panel sehen, wie `/dev/fb0` funktioniert.

## Alles ist eine Datei — auch die Hardware

Im Verzeichnis `/dev` liegen die **Gerätedateien**. Jede steht für ein Stück
Hardware oder eine Kernel-Funktion. Lesen und Schreiben an so einer Datei bedeutet
Lesen und Schreiben am Gerät. Das ist eine der elegantesten Ideen von Unix: Du
brauchst keine Spezial-API, die gewohnten Datei-Werkzeuge genügen.

```sh
ls -l /dev
```

Sieh dir das erste Zeichen jeder Zeile an (die Typ-Spalte aus Lektion 5):

- `c` — ein **Zeichengerät** (*character device*): Daten fließen als Strom, Byte
  für Byte. Tastaturen, serielle Schnittstellen, der Framebuffer.
- `b` — ein **Blockgerät**: Daten in Blöcken mit wahlfreiem Zugriff. Festplatten,
  SD-Karten.

Statt einer Größe stehen bei Gerätedateien zwei Zahlen, die **Major**- und
**Minor**-Nummer. Die Major-Nummer sagt dem Kernel, welcher Treiber zuständig
ist, die Minor-Nummer, welches konkrete Gerät.

## Die nützlichen Pseudogeräte

Manche Gerätedateien hängen an keiner echten Hardware, sind aber im Alltag
unentbehrlich:

- **`/dev/null`** — der Mülleimer. Alles, was du hineinschreibst, ist weg; liest
  du daraus, kommt sofort das Dateiende. Darum landet unerwünschte Ausgabe hier
  (`2> /dev/null`, Lektion 3).

- **`/dev/zero`** — liefert endlos Nullbytes.

- **`/dev/urandom`** — liefert endlos Zufallsbytes.

Probiere (mit `head`/`wc`, damit die endlosen Ströme ein Ende finden):

```sh
echo "verschwinde" > /dev/null
head -c 16 /dev/zero | wc -c
head -c 16 /dev/urandom | od -A n -t x1
```

`od` zeigt die Rohbytes hexadezimal — bei `/dev/urandom` jedes Mal andere, bei
`/dev/zero` lauter Nullen.

## Der Framebuffer: das Panel als Datei

Das Besondere an diesem Board: Der Bildschirm ist die Gerätedatei `/dev/fb0`.
Schreibst du dorthin, erscheint es auf dem Panel. Das kannst du direkt ausprobieren
(am besten, wenn du auf das Panel schauen kannst):

```sh
cat /dev/urandom > /dev/fb0
```

Das füllt den Bildschirm mit buntem Rauschen — jedes Pixel bekommt einen
Zufallswert. Mit **Strg-C** (oder der Strg-C-Taste der Bildschirmtastatur)
brichst du ab. Danach den Schirm schwarz machen:

```sh
cat /dev/zero > /dev/fb0
```

Beide Befehle laufen, bis der Framebuffer voll ist bzw. bis du abbrichst. Dass
ein simples `cat` ein Bild malt, ist kein Trick — es ist die Konsequenz aus
„alles ist eine Datei".

## Eingabegeräte: der Touch

Der Touchscreen erscheint unter `/dev/input/`:

```sh
ls -l /dev/input/
```

Dort liegt mindestens ein `eventN`-Zeichengerät. Es liefert Roh-Ereignisse
(Fingerposition, Berührung los/an) als kleine Datensätze. Die Bildschirmtastatur
`osk` liest genau aus dieser Datei, rechnet die Position in eine Taste um und
tippt das Ergebnis in die Konsole — selbst gebaut, ohne X11, nur über
Gerätedateien. Wie das im Detail funktioniert, steht im Buch.

## Der direkte Draht zum Speicher: /dev/mem

Es gibt sogar eine Gerätedatei für den physischen Speicher und die Register der
Hardware: `/dev/mem`. Weil der Umgang damit heikel ist, bringt dieses Board ein
kleines Hilfsprogramm `p4mem` mit, das 32-Bit-Werte liest und schreibt:

```sh
p4mem 500a0814
```

Das liest ein Register des Display-Controllers. (Welche Adresse was bedeutet,
steht in den Treibern und im Buch.) Schreiben ginge mit `p4mem ADRESSE =WERT` —
aber Finger weg, solange du nicht genau weißt, welches Register du anfasst:
Ein falscher Wert kann die Hardware sofort stören.

> `/dev/mem` ist ein Paradebeispiel für die Macht von root. Auf einem normalen
> Mehrbenutzersystem ist der Zugriff darauf streng beschränkt, denn wer den
> physischen Speicher lesen darf, umgeht jede Sicherheitsgrenze.

## Übungen

**Übung 7.1** — Erzeuge 32 Zufallsbytes und zeige sie hexadezimal an.

<details><summary>Lösung</summary>

```sh
head -c 32 /dev/urandom | od -A n -t x1
```

`-c 32` begrenzt den endlosen Strom auf 32 Bytes.
</details>

**Übung 7.2** — Ist `/dev/fb0` ein Zeichen- oder ein Blockgerät? Wie erkennst du
das?

<details><summary>Lösung</summary>

```sh
ls -l /dev/fb0
```

Das erste Zeichen ist `c` — ein Zeichengerät.
</details>

**Übung 7.3** — Mache den Bildschirm schwarz und danach wieder bunt. Welche zwei
Befehle brauchst du?

<details><summary>Lösung</summary>

```sh
cat /dev/zero > /dev/fb0      # schwarz
cat /dev/urandom > /dev/fb0   # buntes Rauschen (mit Strg-C abbrechen)
```
</details>

**Übung 7.4** — Finde heraus, welche `eventN`-Datei der Touchscreen ist, und wie
viele Eingabegeräte es insgesamt gibt.

<details><summary>Lösung</summary>

```sh
ls /dev/input/
```

Zähle die `event`-Einträge. Welcher der Touch ist, verrät
`cat /sys/class/input/event0/device/name` (Treibername `esp32p4-gt911`).
</details>

**Übung 7.5** — Leite die Fehlermeldung eines absichtlich falschen Befehls nach
`/dev/null`, so dass gar nichts auf dem Bildschirm erscheint.

<details><summary>Lösung</summary>

```sh
cat /gibtsnicht 2> /dev/null
```

Der Kanal 2 (stderr) landet im Mülleimer; es bleibt still.
</details>

---

Weiter mit [Lektion 8 — Booten und init](08-boot-und-init.md).
