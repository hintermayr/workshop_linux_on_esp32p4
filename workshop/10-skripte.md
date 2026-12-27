# Lektion 10 — Shell-Skripte und Abschlussprojekt

## Lernziele

- Befehle in einem Skript bündeln und wiederverwenden.
- Variablen, Argumente, Bedingungen und Schleifen benutzen.
- Exit-Codes verstehen.
- Alles aus dem Workshop in einem kleinen Projekt zusammenführen.

## Ein Skript ist nur eine Datei voller Befehle

Alles, was du bisher getippt hast, kannst du in eine Datei schreiben und auf
einmal ausführen. Das ist ein **Shell-Skript**. Lege eines an:

```sh
cd /tmp
cat > info.sh <<'EOF'
#!/bin/sh
echo "=== System-Info ==="
echo "Kernel:  $(uname -r)"
echo "Rechner: $(uname -m)"
echo "Laufzeit:"
uptime
EOF
chmod +x info.sh
./info.sh
```

Zwei Dinge sind neu:

- Die erste Zeile `#!/bin/sh` ist die **Shebang**. Sie sagt dem System, mit
  welchem Programm die Datei auszuführen ist — hier mit der Shell.
- `$(befehl)` ist eine **Kommando-Ersetzung**: Die Shell führt den Befehl in den
  Klammern aus und setzt seine Ausgabe an dieser Stelle ein. So landet die
  Kernel-Version direkt im Text.

Das `<<'EOF' … EOF` ist ein **Here-Dokument**: Alles dazwischen wird als Eingabe
an `cat` gegeben und so in die Datei geschrieben. Praktisch, um mehrere Zeilen auf
einmal anzulegen.

## Variablen und Argumente

Innerhalb eines Skripts stehen die Argumente als `$1`, `$2`, … bereit, `$#` ist
ihre Anzahl, `$0` der Skriptname:

```sh
cat > gruss.sh <<'EOF'
#!/bin/sh
name=$1
echo "Hallo, ${name:-Unbekannte}!"
echo "Du hast $# Argument(e) übergeben."
EOF
chmod +x gruss.sh
./gruss.sh Welt
./gruss.sh
```

`${name:-Unbekannte}` heißt: nimm `$name`, oder falls leer, das Wort
`Unbekannte`. So fängst du fehlende Eingaben ab.

## Bedingungen

Mit `if` und dem Test-Befehl `[ … ]` triffst du Entscheidungen:

```sh
cat > pruef.sh <<'EOF'
#!/bin/sh
if [ -f /etc/inittab ]; then
	echo "inittab ist da"
else
	echo "inittab fehlt"
fi

if [ "$1" = "hallo" ]; then
	echo "du hast hallo gesagt"
fi
EOF
chmod +x pruef.sh
./pruef.sh hallo
```

Nützliche Tests: `-f datei` (Datei existiert), `-d verz` (Verzeichnis existiert),
`-z "$x"` (Variable leer), `"$a" = "$b"` (Textgleichheit), `"$a" -eq "$b"`
(Zahlengleichheit). Die Anführungszeichen um Variablen sind wichtig, damit leere
Werte den Test nicht zerbrechen.

## Schleifen

**`for`** läuft über eine Liste:

```sh
for i in 1 2 3; do
	echo "Durchgang $i"
done
```

**`while`** läuft, solange eine Bedingung gilt:

```sh
cat > zaehl.sh <<'EOF'
#!/bin/sh
i=1
while [ $i -le 5 ]; do
	echo "i = $i"
	i=$((i + 1))
done
EOF
chmod +x zaehl.sh
./zaehl.sh
```

`$((…))` rechnet ganze Zahlen. Eine praktische `for`-Schleife über echte Dateien:

```sh
for f in /etc/*.conf; do
	echo "$f hat $(wc -l < "$f") Zeilen"
done
```

## Exit-Codes

Jedes Programm hinterlässt beim Beenden eine Zahl, den **Exit-Code**: `0` heißt
Erfolg, alles andere ein Fehler. Die Shell merkt sich den letzten in `$?`:

```sh
ls /etc > /dev/null
echo $?
ls /gibtsnicht 2> /dev/null
echo $?
```

Darauf bauen `&&` („nur wenn der erste gelang") und `||` („nur wenn er
fehlschlug") auf:

```sh
mkdir /tmp/neu && echo "angelegt"
ls /gibtsnicht || echo "gab es nicht"
```

Im eigenen Skript setzt du den Code mit `exit`:

```sh
cat > braucht-root.sh <<'EOF'
#!/bin/sh
if [ "$(id -u)" != "0" ]; then
	echo "Bitte als root ausführen." >&2
	exit 1
fi
echo "Alles gut, du bist root."
EOF
chmod +x braucht-root.sh
./braucht-root.sh; echo "Code: $?"
```

`>&2` schickt die Meldung auf die Fehlerausgabe (Lektion 3), `exit 1` meldet den
Fehler nach außen.

## Abschlussprojekt: ein System-Bericht

Jetzt führst du zusammen, was du gelernt hast. Schreibe ein Skript
`/tmp/bericht.sh`, das einen kleinen Systembericht ausgibt und zusätzlich in eine
Datei `/tmp/bericht.txt` schreibt. Es soll enthalten:

1. eine Überschrift mit Datum,
2. Kernel-Version und Architektur,
3. die Zahl der laufenden Prozesse,
4. den freien Speicher,
5. die IP-Adresse von `eth0` (oder einen Hinweis, falls keine da ist),
6. den Namen und die Auflösung des Panels.

Versuche es erst selbst, mit den Werkzeugen aus allen Lektionen. Eine mögliche
Lösung steht unten.

<details><summary>Lösung</summary>

```sh
cat > /tmp/bericht.sh <<'EOF'
#!/bin/sh
ziel=/tmp/bericht.txt

{
	echo "=== Systembericht vom $(date) ==="
	echo
	echo "Kernel:       $(uname -r) ($(uname -m))"
	echo "Prozesse:     $(ps -ef | grep -v PID | wc -l)"
	echo "Freier RAM:   $(free | grep Mem | tr -s ' ' | cut -d' ' -f4) kB"

	ip=$(ifconfig eth0 2>/dev/null | grep -o 'inet addr:[0-9.]*' | cut -d: -f2)
	if [ -z "$ip" ]; then
		ip=$(ip -o addr show eth0 2>/dev/null | grep -o 'inet [0-9.]*' | cut -d' ' -f2)
	fi
	echo "IP (eth0):    ${ip:-keine}"

	echo "Panel:        $(cat /sys/class/graphics/fb0/name) $(cat /sys/class/graphics/fb0/virtual_size)"
} | tee "$ziel"

echo
echo "(Bericht auch gespeichert in $ziel)"
EOF
chmod +x /tmp/bericht.sh
/tmp/bericht.sh
```

Der Trick ist die Gruppierung `{ … } | tee "$ziel"`: Alle `echo`-Zeilen werden
gemeinsam durch `tee` geschickt, das sie gleichzeitig auf den Bildschirm **und**
in die Datei schreibt. `tr -s ' '` presst mehrere Leerzeichen zu einem zusammen,
damit `cut` die richtige Spalte trifft.
</details>

## Geschafft

Du hast jetzt die Shell, das Dateisystem, Prozesse, Rechte, `/proc` und `/sys`,
Geräte, den Bootvorgang, das Netzwerk und Skripte kennengelernt — und zwar an
einem echten, selbst gebauten Linux auf einem Mikrocontroller. Dasselbe Wissen
trägt dich auf jedem anderen Linux-System.

Wenn du tiefer einsteigen willst, wie dieses System überhaupt auf den ESP32-P4
kam — ohne MMU, mit selbst geschriebenen Treibern für Display, Touch und WLAN —
dann lies das Buch. Dort wird aus jeder Zeile dieses Workshops eine Geschichte.
