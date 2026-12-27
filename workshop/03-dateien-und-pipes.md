# Lektion 3 — Dateien lesen, filtern, umleiten: Pipes und Werkzeuge

## Lernziele

- Dateien anzeigen: `cat`, `less`, `head`, `tail`, `wc`.
- Ein- und Ausgabe umleiten: `>`, `>>`, `<`.
- Programme zu Ketten verbinden: die Pipe `|`.
- Text filtern und umformen: `grep`, `cut`, `sort`, `uniq`, `tr`, `sed`, `find`.

Dies ist die wichtigste Lektion des Workshops. Die Idee „kleine Werkzeuge, die je
eine Sache gut können und sich beliebig verketten lassen" ist das Herz von Unix
und Linux.

## Dateien anzeigen

```sh
cat /etc/passwd
```

`cat` schreibt eine Datei komplett auf den Bildschirm. Bei langen Dateien
scrollt alles durch — dann nimm `less`, einen Blätterer:

```sh
less /etc/passwd
```

In `less` blätterst du mit den Pfeiltasten und mit **Leertaste** (eine Seite
weiter), suchst mit `/suchwort` und verlässt es mit **`q`**.

Nur den Anfang oder das Ende einer Datei:

```sh
head -5 /etc/passwd
tail -3 /etc/passwd
```

Zählen lassen mit `wc` (*word count*):

```sh
wc -l /etc/passwd
```

`-l` zählt Zeilen, `-w` Wörter, `-c` Zeichen.

## Die drei Kanäle

Jedes Programm hat drei Standardkanäle:

- **stdin** (Standardeingabe) — woher es liest, normal die Tastatur.
- **stdout** (Standardausgabe) — wohin es schreibt, normal der Bildschirm.
- **stderr** (Fehlerausgabe) — für Fehlermeldungen, ebenfalls normal der Bildschirm.

Die Shell kann diese Kanäle umlenken.

## Ausgabe umleiten: > und >>

```sh
cd /tmp
echo "Zeile 1" > datei.txt
echo "Zeile 2" >> datei.txt
cat datei.txt
```

- `>` schreibt in die Datei und **überschreibt** deren bisherigen Inhalt.
- `>>` **hängt an**, ohne zu überschreiben.

Fehlermeldungen (stderr) leitest du mit `2>` um, weil stderr den Kanal 2 hat:

```sh
ls /gibtesnicht 2> fehler.txt
cat fehler.txt
```

Soll etwas ganz verschwinden, schicke es nach `/dev/null`, dem „Mülleimer" des
Systems (Lektion 7):

```sh
ls /gibtesnicht 2> /dev/null
```

## Eingabe umleiten: <

```sh
wc -l < /etc/passwd
```

Hier bekommt `wc` seine Eingabe nicht als Argument, sondern über stdin aus der
Datei. Das Ergebnis ist dasselbe, der Weg ein anderer — und genau dieser Weg
führt zur Pipe.

## Die Pipe: |

Die Pipe verbindet die Ausgabe eines Programms direkt mit der Eingabe des
nächsten. Statt eine Zwischendatei anzulegen, fließen die Daten direkt weiter:

```sh
cat /etc/passwd | wc -l
```

Die Ausgabe von `cat` wird zur Eingabe von `wc`. Das Schöne: Du kannst beliebig
viele Programme hintereinanderschalten.

```sh
ls /bin | sort | head -10
```

`ls` listet die Befehle, `sort` sortiert sie, `head` zeigt die ersten zehn.

## Filtern mit grep

`grep` gibt nur die Zeilen aus, die ein Muster enthalten:

```sh
grep root /etc/passwd
grep -v false /etc/passwd
grep -i LINUX /etc/os-release
grep -c bin /etc/passwd
```

- ohne Option: alle Zeilen mit `root`.
- `-v` kehrt um: alle Zeilen **ohne** das Muster.
- `-i` ignoriert Groß-/Kleinschreibung.
- `-c` zählt die Treffer, statt sie auszugeben.

Besonders stark in einer Pipe:

```sh
dmesg | grep -i usb
```

zeigt aus allen Kernel-Meldungen nur die über USB.

## Zerlegen und umformen

- **`cut`** schneidet Spalten heraus. `/etc/passwd` ist mit `:` gegliedert:

  ```sh
  cut -d: -f1 /etc/passwd
  ```

  `-d:` setzt das Trennzeichen auf `:`, `-f1` nimmt das erste Feld — hier also
  alle Benutzernamen.

- **`sort`** sortiert Zeilen, **`uniq`** fasst direkt aufeinanderfolgende gleiche
  Zeilen zusammen (deshalb meist nach `sort`):

  ```sh
  cut -d: -f7 /etc/passwd | sort | uniq -c
  ```

  zählt, welche Login-Shell wie oft vorkommt.

- **`tr`** ersetzt oder löscht einzelne Zeichen:

  ```sh
  echo "hallo welt" | tr a-z A-Z
  ```

  macht Großbuchstaben daraus.

- **`sed`** ist der Stream-Editor für Ersetzungen auf ganzen Zeilen:

  ```sh
  echo "ich mag Windows" | sed 's/Windows/Linux/'
  ```

  `s/alt/neu/` ersetzt das erste Vorkommen pro Zeile; mit `s/alt/neu/g` alle.

> Dieses kleine System hat kein `awk`. Für Spalten nimmst du `cut`, für
> Ersetzungen `sed` — das deckt fast alles ab, was man im Alltag braucht.

## Dateien suchen mit find

`find` durchsucht einen Verzeichnisbaum nach Kriterien:

```sh
find /etc -name "*.conf"
find /etc -type f
find / -name "passwd" 2> /dev/null
```

- `-name` filtert nach Namensmuster (in Anführungszeichen, damit die Shell das
  `*` nicht selbst ersetzt).
- `-type f` nur Dateien, `-type d` nur Verzeichnisse.
- Das `2> /dev/null` am Ende schluckt die „Permission denied"-Meldungen bei einer
  Suche über das ganze System.

Gefundene Dateien an einen weiteren Befehl übergeben:

```sh
find /etc -name "*.conf" | xargs wc -l
```

`xargs` nimmt die Zeilen von `find` und hängt sie als Argumente an `wc`.

## Übungen

**Übung 3.1** — Wie viele Benutzerkonten hat das System? (Jede Zeile in
`/etc/passwd` ist ein Konto.)

<details><summary>Lösung</summary>

```sh
wc -l < /etc/passwd
```

Oder `cat /etc/passwd | wc -l`.
</details>

**Übung 3.2** — Gib nur die Benutzernamen aller Konten aus, alphabetisch
sortiert.

<details><summary>Lösung</summary>

```sh
cut -d: -f1 /etc/passwd | sort
```
</details>

**Übung 3.3** — Schreibe die Zahlen 1 bis 5 (eine pro Zeile) in eine Datei
`/tmp/zahlen.txt` und gib dann nur die letzten zwei Zeilen aus.

<details><summary>Lösung</summary>

```sh
seq 5 > /tmp/zahlen.txt
tail -2 /tmp/zahlen.txt
```

`seq 5` erzeugt die Zahlen 1..5.
</details>

**Übung 3.4** — Finde in den Kernel-Meldungen alle Zeilen, die `dsi` enthalten
(das ist der Display-Treiber), und zähle sie.

<details><summary>Lösung</summary>

```sh
dmesg | grep -i dsi | wc -l
```

Oder kürzer `dmesg | grep -ci dsi`.
</details>

**Übung 3.5** — Welche Login-Shells gibt es im System, und wie oft kommt jede
vor? (Die Shell ist das siebte Feld in `/etc/passwd`.)

<details><summary>Lösung</summary>

```sh
cut -d: -f7 /etc/passwd | sort | uniq -c
```

`uniq -c` stellt jeder Gruppe ihre Anzahl voran.
</details>

**Übung 3.6** — Erzeuge mit einer Pipe aus `ls /bin` eine Datei
`/tmp/befehle.txt`, die alle Befehle sortiert enthält, und gib dann aus, wie
viele es sind.

<details><summary>Lösung</summary>

```sh
ls /bin | sort > /tmp/befehle.txt
wc -l < /tmp/befehle.txt
```
</details>

---

Weiter mit [Lektion 4 — Prozesse und Jobs](04-prozesse.md).
