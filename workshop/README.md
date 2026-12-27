# Linux-Grundlagen-Workshop am ESP32-P4

Ein Workshop, der Linux von Grund auf vermittelt — nicht an einem fertigen
Desktop, sondern an dem winzigen, selbst gebauten NoMMU-Linux, das auf dem
ESP32-P4 bis zur Shell bootet. Das ist eine ungewöhnlich ehrliche Lernumgebung:
Es gibt kein `systemd`, keine grafische Oberfläche, keine zehn Abstraktionen
zwischen dir und dem Kernel. Du siehst jeden Prozess, jedes Gerät und jede
Kernel-Meldung direkt. Was du hier lernst, gilt auf jedem Linux — vom Router
über den Raspberry Pi bis zum Rechenzentrum.

## Für wen ist das?

Für alle, die Linux wirklich verstehen wollen: die Shell, das Dateisystem,
Prozesse, Rechte, Geräte, den Bootvorgang und das Netzwerk. Vorkenntnisse sind
nicht nötig. Wenn du schon Linux kennst, nutze den Workshop als kompakte
Auffrischung mit einem besonders durchschaubaren System.

## Was du brauchst

- Das ESP32-P4-Board mit dem geflashten NoMMU-Linux (Build und Flashen stehen im
  Buch und in [`../nommu-linux/`](../nommu-linux/)).
- **Entweder** eine serielle Konsole am PC: Das Board meldet sich als
  USB-Serial-JTAG-Gerät (unter Linux meist `/dev/ttyACM0`), 115200 Baud. Ein
  Terminalprogramm wie `picocom`, `minicom` oder `screen` öffnet die Verbindung:

  ```sh
  picocom -b 115200 /dev/ttyACM0
  ```

- **Oder** das 7"-Panel mit der Touch-Bildschirmtastatur: Dort erscheint
  derselbe Login-Prompt, und du tippst direkt auf dem Glas.

Angemeldet wird als Benutzer `root` mit dem Passwort `mammut`. Nach dem Login
steht ein Prompt wie dieser auf dem Schirm:

```
~ #
```

Das ist die Shell. Hier findet der ganze Workshop statt.

## Wie du den Workshop benutzt

Arbeite die Lektionen der Reihe nach durch. Jede erklärt ein Thema, zeigt
Befehle zum Mittippen und schließt mit Übungen. Die Lösungen stehen aufklappbar
direkt darunter — versuche es erst selbst, bevor du sie öffnest.

Tippe die Beispiele wirklich ab. Linux lernt man nicht durch Lesen, sondern
durch Ausprobieren, Fehler machen und die Fehlermeldung verstehen.

## Die Lektionen

1. [Die Shell — der erste Kontakt](01-shell.md)
2. [Das Dateisystem — Pfade, Verzeichnisse, Dateien](02-dateisystem.md)
3. [Dateien lesen, filtern, umleiten — Pipes und Werkzeuge](03-dateien-und-pipes.md)
4. [Prozesse und Jobs — was gerade läuft](04-prozesse.md)
5. [Benutzer, Rechte, Eigentümer](05-rechte.md)
6. [Der Kernel spricht — /proc und /sys](06-proc-und-sys.md)
7. [Geräte und /dev — Dateien, die Hardware sind](07-geraete.md)
8. [Booten und init — wie das System hochkommt](08-boot-und-init.md)
9. [Netzwerk — Schnittstellen, Ping, DHCP, SSH](09-netzwerk.md)
10. [Shell-Skripte und Abschlussprojekt](10-skripte.md)

## Eine Eigenheit dieses Boards

Der ESP32-P4 hat **keine MMU** (Speicherverwaltungseinheit). Für dich als
Lernenden ändert das fast nichts — die Shell, die Befehle und die Konzepte sind
dieselben wie überall. Eine Sache fällt aber auf: Gelegentlich scheitert der
Start eines größeren Programms mit

```
binfmt_flat: Unable to allocate RAM for process text/data, errno -12
```

Das ist kein Fehler von dir. Ohne MMU braucht jedes Programm seinen Speicher am
Stück, und nach einer Weile ist der RAM zerstückelt. Versuche den Befehl einfach
noch einmal, oder starte das Board neu. Warum das so ist, erfährst du in
Lektion 6 und ausführlich im Buch.

Die Shell auf diesem Board ist `hush` aus BusyBox, nicht `bash`. Sie kann fast
alles, was du brauchst, aber einige Komfortfunktionen großer Shells fehlen. Der
Workshop benutzt nur, was hier wirklich vorhanden ist.
