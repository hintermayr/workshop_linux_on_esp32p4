# Lektion 2 — Das Dateisystem: Pfade, Verzeichnisse, Dateien

## Lernziele

- Den Verzeichnisbaum und seine wichtigsten Äste verstehen.
- Zwischen absoluten und relativen Pfaden unterscheiden.
- Sich bewegen, Verzeichnisse und Dateien anlegen, kopieren, verschieben, löschen.
- Mit Platzhaltern (Globbing) mehrere Dateien auf einmal ansprechen.

## Ein einziger Baum

In Linux gibt es keine Laufwerksbuchstaben. Alles hängt an **einem** Baum, dessen
Wurzel `/` heißt (gesprochen „root", nicht zu verwechseln mit dem Benutzer root).
Jede Datei und jedes Verzeichnis hat einen Platz in diesem Baum.

Sieh dir die Wurzel an:

```sh
ls /
```

Du siehst Verzeichnisse wie diese — bei fast jedem Linux dieselben Namen, weil
sie einem Standard folgen (dem *Filesystem Hierarchy Standard*):

| Verzeichnis | Inhalt |
|---|---|
| `/bin`, `/sbin`, `/usr` | Programme (Befehle) |
| `/etc` | Konfigurationsdateien, reiner Text |
| `/dev` | Geräte (Lektion 7) |
| `/proc`, `/sys` | der Kernel als Dateien (Lektion 6) |
| `/tmp`, `/run` | flüchtige Daten, nach dem Neustart weg |
| `/root` | Heimatverzeichnis des Benutzers root |

## Absolute und relative Pfade

Ein **absoluter Pfad** beginnt mit `/` und beschreibt den Weg von der Wurzel aus,
zum Beispiel `/etc/passwd`. Ein **relativer Pfad** beginnt ohne `/` und geht vom
aktuellen Verzeichnis aus.

Zwei Kürzel helfen dabei:

- `.` ist das aktuelle Verzeichnis.
- `..` ist das übergeordnete Verzeichnis (eine Ebene höher).

Bewegen tust du dich mit `cd` (*change directory*), nachsehen mit `pwd`:

```sh
cd /etc
pwd
cd ..
pwd
cd
pwd
```

`cd` ganz ohne Ziel bringt dich immer zurück in dein Heimatverzeichnis. `cd -`
springt zum vorherigen Verzeichnis zurück.

## Schauen: ls

`ls` listet den Inhalt eines Verzeichnisses. Mit Optionen wird es aussagekräftig:

```sh
ls /etc
ls -l /etc
ls -la /etc
ls -lh /etc
```

- `-l` (langes Format) zeigt pro Datei eine Zeile mit Rechten, Eigentümer, Größe
  und Datum. Die Rechte entschlüsseln wir in Lektion 5.
- `-a` zeigt auch **versteckte** Einträge. In Linux ist eine Datei versteckt,
  wenn ihr Name mit einem Punkt beginnt (z. B. `.profile`). Das ist reine
  Konvention, kein besonderes Attribut.
- `-h` macht Größenangaben lesbar (`4.0K` statt `4096`).

## Anlegen, kopieren, verschieben, löschen

Gehe erst an einen Ort, an dem du gefahrlos spielen kannst. `/tmp` ist dafür
gemacht — sein Inhalt verschwindet beim nächsten Neustart:

```sh
cd /tmp
mkdir uebung
cd uebung
```

Eine leere Datei anlegen, Inhalt hineinschreiben, ansehen:

```sh
touch leer.txt
echo "erste Zeile" > notiz.txt
cat notiz.txt
```

Das `>` leitet die Ausgabe von `echo` in eine Datei um, statt sie auf den
Bildschirm zu schreiben. Mehr dazu in Lektion 3.

Kopieren, umbenennen/verschieben, löschen:

```sh
cp notiz.txt kopie.txt
mv kopie.txt zweite.txt
ls
rm leer.txt
```

Verzeichnisse:

```sh
mkdir -p a/b/c
ls -R a
rm -r a
```

- `mkdir -p` legt gleich eine ganze Verschachtelung an.
- `ls -R` listet rekursiv, also mit allen Unterverzeichnissen.
- `rm -r` löscht ein Verzeichnis samt Inhalt.

> **Vorsicht:** `rm` fragt nicht nach und kennt keinen Papierkorb. Was weg ist,
> ist weg. Als `root` kann ein unbedachtes `rm -r` großen Schaden anrichten.
> Prüfe vor jedem `rm -r` mit `ls` oder `pwd`, wo du stehst.

## Platzhalter (Globbing)

Die Shell ersetzt bestimmte Zeichen durch passende Dateinamen, **bevor** der
Befehl läuft:

- `*` steht für beliebig viele Zeichen.
- `?` steht für genau ein Zeichen.
- `[abc]` steht für eines der Zeichen in der Klammer.

Probiere:

```sh
cd /tmp/uebung
touch bild1.png bild2.png text.txt
ls *.png
ls bild?.png
rm *.png
```

Das `*.png` sieht nie das Programm `ls` — die Shell setzt vorher die passenden
Namen ein. Das gilt für jeden Befehl, auch für `rm`, was die Vorsicht von oben
noch wichtiger macht.

## Verknüpfungen

Mit `ln -s` legst du einen **symbolischen Link** an — einen Verweis auf eine
andere Datei, vergleichbar mit einer Verknüpfung:

```sh
echo "Ziel" > ziel.txt
ln -s ziel.txt verweis.txt
cat verweis.txt
ls -l verweis.txt
```

Im `ls -l` siehst du am Pfeil `verweis.txt -> ziel.txt`, dass es ein Link ist.
Das System benutzt solche Links an vielen Stellen; in `/bin` zeigen fast alle
Befehle als Links auf ein einziges Programm namens `busybox` (mehr dazu im Buch).

## Übungen

**Übung 2.1** — Wechsle nach `/etc`, lass dir alle Einträge im langen Format samt
versteckten anzeigen und kehre dann mit einem einzigen Befehl in dein
Heimatverzeichnis zurück.

<details><summary>Lösung</summary>

```sh
cd /etc
ls -la
cd
```

`cd` ohne Argument führt immer nach `$HOME`.
</details>

**Übung 2.2** — Lege in `/tmp` ein Verzeichnis `projekt` mit den Unterordnern
`src` und `doc` in einem einzigen Befehl an.

<details><summary>Lösung</summary>

```sh
mkdir -p /tmp/projekt/src /tmp/projekt/doc
```

`mkdir` nimmt mehrere Ziele; `-p` legt fehlende Zwischenebenen an.
</details>

**Übung 2.3** — Erzeuge in `/tmp/projekt/src` drei Dateien `a.c`, `b.c`, `c.txt`.
Lösche danach in einem Befehl alle `.c`-Dateien, aber nicht die `.txt`.

<details><summary>Lösung</summary>

```sh
cd /tmp/projekt/src
touch a.c b.c c.txt
rm *.c
ls
```

`*.c` trifft nur `a.c` und `b.c`; `c.txt` bleibt.
</details>

**Übung 2.4** — Du stehst in `/tmp/projekt/src`. Gib den Inhalt von `/tmp/projekt`
mit einem **relativen** Pfad aus (ohne führendes `/`).

<details><summary>Lösung</summary>

```sh
ls ..
```

`..` ist das übergeordnete Verzeichnis, also `/tmp/projekt`.
</details>

**Übung 2.5** — Räume auf: Lösche das ganze Verzeichnis `/tmp/projekt` samt
Inhalt. Prüfe vorher mit `pwd`, dass du nicht versehentlich woanders stehst.

<details><summary>Lösung</summary>

```sh
cd /tmp
pwd
rm -r projekt
```

Erst aus dem Verzeichnis heraustreten, Standort prüfen, dann rekursiv löschen.
</details>

---

Weiter mit [Lektion 3 — Dateien lesen, filtern, umleiten](03-dateien-und-pipes.md).
