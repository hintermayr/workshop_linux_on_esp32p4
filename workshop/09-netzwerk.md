# Lektion 9 — Netzwerk: Schnittstellen, Ping, DHCP, SSH

## Lernziele

- Netzwerkschnittstellen auflisten und ihre Adressen lesen.
- Die Erreichbarkeit mit `ping` prüfen.
- Verstehen, wie DHCP automatisch eine Adresse besorgt.
- Namen auflösen (DNS) und sich per SSH mit dem Board verbinden.

## Die Schnittstellen

Eine Netzwerkschnittstelle (*interface*) ist der Zugang zu einem Netz. Liste sie
mit dem klassischen `ifconfig` oder dem moderneren `ip`:

```sh
ifconfig
ip addr
```

Auf diesem Board findest du meist drei:

- **`lo`** — das Loopback, das Board mit sich selbst (Adresse `127.0.0.1`). Gibt
  es auf jedem Linux.
- **`eth0`** — der kabelgebundene Ethernet-Anschluss.
- **`ethsta0`** — das WLAN, bereitgestellt über den ESP32-C6-Funkchip.

Für jede siehst du die IP-Adresse (`inet`), die Hardware-Adresse (MAC) und ob sie
aktiv ist (`UP`, `RUNNING`).

Nur die IP-Adresse von `eth0`:

```sh
ip -o addr show eth0
```

## Erreichbarkeit prüfen: ping

`ping` schickt kleine Testpakete und misst die Antwortzeit. **Wichtig:** Ohne
Begrenzung läuft es endlos — gib mit `-c` die Anzahl vor:

```sh
ping -c 3 192.168.30.1
```

Läuft ein `ping` doch einmal ohne Ende, hol dich mit **Strg-C** zurück (auf dem
Panel mit der Strg-C-Taste der Bildschirmtastatur).

Probiere zuerst das Gateway (den Router, meist `…​.1` im Netz), dann einen Namen:

```sh
ping -c 3 192.168.30.1
ping -c 3 google.de
```

Klappt die IP-Adresse, aber nicht der Name, dann ist die **Namensauflösung** das
Problem, nicht die Verbindung — dazu gleich mehr.

## DHCP: die Adresse kommt von selbst

Woher hat `eth0` ihre Adresse? Von einem **DHCP**-Server im Netz (meist dem
Router). Beim Booten startet das Skript `S40network` den Client `udhcpc`, der
nach einer Adresse fragt und sie zugeteilt bekommt. Du siehst die Spuren im
Kernel-Log:

```sh
dmesg | grep -i eth0
```

und die laufende Adresse eben per `ifconfig`. Die zugeteilte Adresse (der
*Lease*) gilt eine Weile und wird automatisch erneuert.

## Namen auflösen: DNS

Menschen merken sich Namen, das Netz braucht Zahlen. Die Übersetzung erledigt
**DNS**. Welche DNS-Server das Board benutzt, steht in:

```sh
cat /etc/resolv.conf
```

Steht dort ein `nameserver`, sollte das Auflösen funktionieren. Fehlt die Datei
oder der Eintrag, schlägt `ping google.de` fehl, während `ping` auf eine
IP-Adresse klappt — der typische „das Internet geht nicht"-Irrtum, der in
Wahrheit nur ein DNS-Problem ist.

## Verbindungen ansehen: netstat

Welche Netzwerkverbindungen und offenen Ports gibt es?

```sh
netstat -tln
```

- `-t` nur TCP, `-l` nur lauschende (offene) Ports, `-n` Zahlen statt Namen.

Auf diesem Board siehst du hier den SSH-Dienst lauschen (Port 22).

## Dateien holen: wget

```sh
wget -O /tmp/seite.html http://example.com
head /tmp/seite.html
```

`wget` lädt eine Datei herunter, `-O` bestimmt den Zielnamen. Gut, um die
Verbindung über die reine Erreichbarkeit hinaus zu testen.

## SSH: aus der Ferne auf das Board

Das Board bringt einen SSH-Server mit (`dropbear`, gestartet über die
Dienste). Von einem anderen Rechner im selben Netz verbindest du dich so (ersetze
die IP durch die, die `ifconfig` auf dem Board zeigt):

```sh
ssh root@192.168.30.95
```

Das Passwort ist `mammut`. Danach hast du dieselbe Shell wie über die serielle
Konsole — nur über das Netz. Beim ersten Mal fragt SSH, ob du dem Board vertraust;
das bestätigst du mit `yes`.

## Übungen

**Übung 9.1** — Welche IP-Adresse hat `eth0` gerade? Nenne nur die Adresse.

<details><summary>Lösung</summary>

```sh
ifconfig eth0 | grep inet
```

Oder `ip -o addr show eth0`. Die Adresse steht hinter `inet`.
</details>

**Übung 9.2** — Prüfe mit genau drei Paketen, ob das Gateway erreichbar ist.

<details><summary>Lösung</summary>

```sh
ping -c 3 192.168.30.1
```

(Gateway-Adresse ggf. an dein Netz anpassen — meist die `.1`.)
</details>

**Übung 9.3** — Finde heraus, ob das Board einen DNS-Server kennt.

<details><summary>Lösung</summary>

```sh
cat /etc/resolv.conf
```

Eine `nameserver`-Zeile bedeutet: Namensauflösung ist eingerichtet.
</details>

**Übung 9.4** — Zeige alle lauschenden TCP-Ports. Auf welchem Port wartet der
SSH-Dienst?

<details><summary>Lösung</summary>

```sh
netstat -tln
```

SSH lauscht auf Port 22.
</details>

**Übung 9.5** — Erkläre in einem Satz, warum `ping -c 3 8.8.8.8` klappen kann,
obwohl `ping -c 3 google.de` fehlschlägt.

<details><summary>Lösung</summary>

Die Verbindung ins Netz steht (die IP-Adresse ist erreichbar), aber die
Namensauflösung per DNS ist nicht eingerichtet, deshalb kann der Name nicht in
eine Adresse übersetzt werden.
</details>

---

Weiter mit [Lektion 10 — Shell-Skripte und Abschlussprojekt](10-skripte.md).
