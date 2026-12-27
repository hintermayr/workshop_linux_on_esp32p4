# Lektion 1 — Die Shell: der erste Kontakt

## Lernziele

- Verstehen, was Kernel, Userspace und Shell sind.
- Befehle eingeben, ihre Struktur erkennen, Hilfe finden.
- Die Kommandozeile effizient bedienen: History, Vervollständigung, Abbruch.

## Kernel, Userspace, Shell

Linux ist zunächst nur der **Kernel**: das Programm, das direkt auf der Hardware
läuft, den Speicher verwaltet, Prozesse einteilt und mit den Geräten redet. Mit
dem Kernel selbst redest du nie direkt. Zwischen dir und ihm steht der
**Userspace** — alle gewöhnlichen Programme. Das erste davon ist `init`
(Lektion 8), und das Programm, mit dem du gerade tippst, ist die **Shell**.

Die Shell ist ein ganz normales Programm. Sie liest, was du schreibst, startet
daraufhin andere Programme und zeigt deren Ausgabe an. Auf diesem Board heißt
die Shell `hush` und meldet sich mit dem **Prompt**:

```
~ #
```

Die Tilde `~` steht für dein Heimatverzeichnis (bei `root` ist das `/root`), und
das `#` zeigt an, dass du als `root` angemeldet bist. Ein gewöhnlicher Benutzer
sähe stattdessen ein `$`.

## Der erste Befehl

Tippe:

```sh
echo Hallo Linux
```

und drücke Enter. Die Shell gibt aus:

```
Hallo Linux
```

`echo` ist ein Programm, das seine Argumente wieder ausgibt. Damit hast du schon
die Grundstruktur jedes Befehls gesehen:

```
BEFEHL  ARGUMENT1  ARGUMENT2 ...
```

Der erste Teil ist das Kommando, danach folgen durch Leerzeichen getrennt die
Argumente. Viele Argumente beginnen mit einem Bindestrich — das sind **Optionen**
(auch Schalter genannt), die das Verhalten ändern:

```sh
echo -n Kein_Zeilenumbruch
```

Mit `-n` lässt `echo` den abschließenden Zeilenumbruch weg. Der Prompt klebt
danach direkt hinter der Ausgabe.

## Wer bin ich, wo bin ich, wie spät ist es?

Drei harmlose Befehle, die jeder sofort versteht:

```sh
whoami
pwd
date
uname -a
```

- `whoami` nennt deinen Benutzernamen (`root`).
- `pwd` (*print working directory*) zeigt, in welchem Verzeichnis du gerade bist.
- `date` zeigt Datum und Uhrzeit.
- `uname -a` beschreibt den Kernel: Name, Version, Architektur. Hier siehst du
  `Linux`, die Version `6.12.0` und `riscv32` — die Architektur dieses Boards.

## Hilfe finden

Dieses System ist absichtlich klein; es hat keine `man`-Seiten. Dafür bringt
fast jedes BusyBox-Kommando eine Kurzhilfe mit, wenn du `--help` anhängst:

```sh
ls --help
```

Mit `help` (ohne weiteres) listet die Shell ihre eingebauten Befehle auf. Und
`which` verrät, wo ein Kommando im Dateisystem liegt:

```sh
which echo
which ls
```

Manche Befehle sind gar keine eigenen Programme, sondern direkt in die Shell
eingebaut (zum Beispiel `cd` und `echo`). Für die findet `which` nichts — das ist
normal.

## Die Kommandozeile bedienen

Ein paar Griffe, die dir viel Tipparbeit sparen:

- **Pfeil hoch / runter** blättert durch die zuletzt eingegebenen Befehle. Du
  musst nichts zweimal tippen.
- **Tab** vervollständigt Befehls- und Dateinamen. Tippe `ec` und drücke Tab —
  die Shell ergänzt zu `echo`.
- **Strg-C** bricht den laufenden Befehl ab. Merke dir das gut: Wenn ein Programm
  nicht mehr aufhört (zum Beispiel ein `ping` ohne Ende), holt Strg-C dich zurück
  zum Prompt.
- **Strg-L** oder `clear` leert den Bildschirm.
- **Strg-D** am leeren Prompt beendet die Shell (und meldet dich ab).

Auf dem Panel mit der Bildschirmtastatur gibt es für Strg-C eine eigene Taste in
der unteren Leiste — denn ohne echte Tastatur bräuchtest du sie sonst nicht
auslösen können.

## Mehrere Befehle, Umgebungsvariablen

Mehrere Befehle in einer Zeile trennst du mit Semikolon:

```sh
date; whoami; pwd
```

Die Shell kennt **Variablen**. Manche sind vorbelegt, etwa `$HOME` (dein
Heimatverzeichnis) und `$PATH` (die Liste der Verzeichnisse, in denen die Shell
nach Programmen sucht):

```sh
echo $HOME
echo $PATH
```

Eigene Variablen setzt du ohne Leerzeichen um das `=`:

```sh
name=Welt
echo Hallo $name
```

Mehr zu Variablen und Skripten in Lektion 10.

## Übungen

**Übung 1.1** — Lass dir in einer einzigen Zeile nacheinander deinen
Benutzernamen, das aktuelle Verzeichnis und die Kernel-Architektur anzeigen.

<details><summary>Lösung</summary>

```sh
whoami; pwd; uname -m
```

`uname -m` gibt nur die Maschinen-Architektur aus (`riscv32`), ohne den Rest.
</details>

**Übung 1.2** — Finde heraus, ob `clear` ein eigenes Programm ist oder in die
Shell eingebaut.

<details><summary>Lösung</summary>

```sh
which clear
```

Gibt `/usr/bin/clear` aus — also ein eigenes Programm. Bei einem eingebauten
Befehl wie `cd` käme keine Ausgabe.
</details>

**Übung 1.3** — Setze eine Variable `gruss` auf den Wert `Moin` und gib damit
`Moin Linux` aus.

<details><summary>Lösung</summary>

```sh
gruss=Moin
echo $gruss Linux
```
</details>

**Übung 1.4** — Gib den Inhalt von `$PATH` aus und überlege: Warum musst du `ls`
tippen und nicht den vollen Pfad `/bin/ls`?

<details><summary>Lösung</summary>

```sh
echo $PATH
```

`$PATH` enthält unter anderem `/bin`. Die Shell durchsucht alle Verzeichnisse aus
`$PATH` nach dem Programmnamen, deshalb genügt `ls`. Du *darfst* aber auch
`/bin/ls` schreiben — das funktioniert ebenfalls.
</details>

---

Weiter mit [Lektion 2 — Das Dateisystem](02-dateisystem.md).
