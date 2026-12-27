# Lektion 4 — Prozesse und Jobs: was gerade läuft

## Lernziele

- Verstehen, was ein Prozess ist und wie er eine PID bekommt.
- Laufende Prozesse auflisten: `ps`, `top`.
- Programme im Hinter- und Vordergrund steuern: `&`, `jobs`, `fg`, `bg`.
- Prozessen Signale schicken: `kill`, Strg-C, Strg-Z.

## Was ist ein Prozess?

Jedes laufende Programm ist ein **Prozess**. Startest du ein Programm zweimal,
gibt es zwei Prozesse. Jeder bekommt vom Kernel eine eindeutige Nummer, die
**PID** (*process ID*). Prozesse stammen immer von einem anderen Prozess ab, der
sie gestartet hat — das ist ihr **Elternprozess** mit der **PPID**. Ganz oben
steht `init` mit der PID 1 (Lektion 8).

## Alle Prozesse ansehen: ps

```sh
ps
```

Das zeigt die Prozesse deiner Sitzung. Für **alle** Prozesse des Systems:

```sh
ps -ef
```

Du siehst eine Zeile pro Prozess mit PID, Elternprozess und dem Programmnamen.
Auf diesem Board findest du darunter lauter alte Bekannte:

- `init` mit PID 1,
- je ein `getty` für die serielle Konsole und für das Panel (`tty1`),
- `osk`, die Bildschirmtastatur,
- `udhcpc`, der die Netzwerkadresse holt,
- `dropbear`, der SSH-Dienst,
- und deine Shell `hush` selbst.

Einen bestimmten Prozess suchst du mit einer Pipe:

```sh
ps -ef | grep osk
```

Oder du fragst nur nach der PID:

```sh
pidof osk
```

## Live zusehen: top

`top` zeigt fortlaufend, welche Prozesse am meisten Rechenzeit und Speicher
verbrauchen, und aktualisiert sich jede Sekunde:

```sh
top
```

Oben stehen die Gesamtlast und der Speicher, darunter die Prozessliste.
**Beenden** tust du `top` mit der Taste **`q`**.

Auf dem Panel ist `top` ein gutes Beispiel für die Strg-C-Taste der
Bildschirmtastatur: Ein Vollbildprogramm wie `top` lässt sich dort mit der
Steuerleiste abbrechen. Genau dafür wurde sie eingebaut.

## Vordergrund und Hintergrund

Normalerweise läuft ein Befehl im **Vordergrund**: Die Shell wartet, bis er
fertig ist, und nimmt erst dann wieder Eingaben an. Hängst du ein `&` an, läuft
er im **Hintergrund**, und du behältst den Prompt:

```sh
sleep 60 &
```

Die Shell meldet eine Jobnummer in eckigen Klammern und die PID. `sleep 60` tut
60 Sekunden lang nichts — hier nur als harmloses Beispiel. Deine
Hintergrundjobs listest du mit:

```sh
jobs
```

Einen Job zurück in den Vordergrund holst du mit `fg`, in den Hintergrund
schickst du ihn mit `bg`.

**Strg-Z** hält den Vordergrundprozess an und legt ihn als gestoppten Job
beiseite. Probiere:

```sh
sleep 60
```

Drücke **Strg-Z** — die Shell meldet den gestoppten Job. Dann:

```sh
bg
jobs
fg
```

`bg` lässt ihn im Hintergrund weiterlaufen, `fg` holt ihn zurück. Mit Strg-C
beendest du ihn im Vordergrund.

## Signale: so redet man mit Prozessen

Ein **Signal** ist eine kurze Nachricht an einen Prozess. Die wichtigsten:

| Signal | Nummer | Bedeutung |
|---|---|---|
| `SIGINT` | 2 | „Bitte abbrechen" — das schickt Strg-C |
| `SIGTERM` | 15 | „Bitte beenden" — der höfliche Standard |
| `SIGKILL` | 9 | „Sofort abschießen" — lässt sich nicht ignorieren |
| `SIGTSTP` | 20 | „Anhalten" — das schickt Strg-Z |

Signale schickst du mit `kill` an eine PID:

```sh
sleep 120 &
```

Merke dir die gemeldete PID, dann:

```sh
kill PID
```

schickt `SIGTERM` (höfliches Beenden). Reagiert ein Prozess nicht, hilft der
Holzhammer:

```sh
kill -9 PID
```

`SIGKILL` kann kein Programm abfangen. Mit dem Namen statt der PID arbeitet
`killall`:

```sh
sleep 200 &
killall sleep
```

> **Vorsicht als root:** `kill` fragt nicht nach. Ein `kill 1` zum Beispiel
> würde versuchen, `init` zu beenden. Schieß nur Prozesse ab, die du selbst
> gestartet hast, oder von denen du genau weißt, was sie tun.

## Woher der Prozess seine Nummer nimmt

Jeder Prozess hat im Kernel einen Eintrag, den du sogar als Datei sehen kannst —
unter `/proc/PID/`. Das ist der Übergang zur nächsten Lektion:

```sh
ls /proc/1/
cat /proc/1/comm
```

`/proc/1/comm` nennt den Namen des Prozesses mit PID 1 — also `init`.

## Übungen

**Übung 4.1** — Finde die PID der Bildschirmtastatur `osk` auf zwei verschiedenen
Wegen.

<details><summary>Lösung</summary>

```sh
pidof osk
ps -ef | grep osk
```

Der zweite Weg zeigt auch die `grep osk`-Zeile selbst — das ist normal.
</details>

**Übung 4.2** — Starte `sleep 300` im Hintergrund, überprüfe mit `jobs`, dass es
läuft, und beende es dann gezielt über seine PID.

<details><summary>Lösung</summary>

```sh
sleep 300 &
jobs
kill %1
```

`%1` meint den Job Nummer 1; du kannst auch die echte PID aus der Meldung
verwenden.
</details>

**Übung 4.3** — Starte `top`, sieh dir an, welcher Prozess ganz oben steht, und
verlasse es wieder.

<details><summary>Lösung</summary>

```sh
top
```

Mit `q` beenden. Auf dem Panel: die Strg-C-Taste der Bildschirmtastatur.
</details>

**Übung 4.4** — Wie viele Prozesse laufen insgesamt auf dem System? (Tipp:
`ps -ef` hat eine Kopfzeile, die nicht mitzählt.)

<details><summary>Lösung</summary>

```sh
ps -ef | grep -v PID | wc -l
```

`grep -v PID` entfernt die Überschriftszeile vor dem Zählen.
</details>

**Übung 4.5** — Welche PID hat `init`, und wie heißt der Prozess laut Kernel?

<details><summary>Lösung</summary>

```sh
pidof init
cat /proc/1/comm
```

`init` hat immer PID 1; `/proc/1/comm` bestätigt den Namen.
</details>

---

Weiter mit [Lektion 5 — Benutzer, Rechte, Eigentümer](05-rechte.md).
