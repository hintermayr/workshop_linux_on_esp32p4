# WLAN-Control-Clients (riscv32-nommu bFLT) — Schritt NACH dem C6-Flash

Diese bFLT-Binaries laufen auf dem NoMMU-Linux-Board (riscv32, uClibc, BFLT v4)
und sprechen über den esp-hosted-mcu-Control-Pfad (`/dev/esps0`) mit dem C6.
Sie sind der **letzte Schritt** der WLAN-Kette — erst nach erfolgreichem C6-Flash
(Weg A `../c6-ota-flasher/` oder Weg B `../c6-firmware/`) sinnvoll.

(Vorher nur ins flüchtige Scratchpad gebaut; hier durable gesichert.)

## Dateien

- **wifi_sta.bflt** (455 KB) — voller WiFi-STA-Client aus
  `esp-hosted-mcu-src/examples/wifi/sta/linux_802_3_host/c_app`, cross-kompiliert
  via Buildroot-Toolchain (`_buildroot/output/host/bin/riscv32-buildroot-linux-uclibc-*`
  + elf2flt), Patches: fork→vfork, pthread_setname_np-Guard, DHCP-Backend=NONE,
  ext-wifi-Features (itwt/dpp/ent) aus. **SSID = mammutnet** (PW einkompiliert).
  Verbindet den C6 mit mammutnet; danach `udhcpc -i ethsta0`.
- **mini.bflt** (410 KB) — minimaler RPC-Diagnose-Client (wifi_init + set_mode,
  mit TX/RX-Hexdump). Diente dem Echo-Beweis gegen die Werks-FW. Nützlich, um nach
  dem Flash zu prüfen, ob der C6 RPC jetzt VERARBEITET (nicht mehr nur echot).

## ⚠️ Bekannte Einschränkung (ehrlich)

`wifi_sta.bflt` zeigte in der früheren Session einen **Silent-Hang** (keine Logs vor
`main`) — Verdacht: RPC-Inkompatibilität mit der ALTEN Werks-C6-FW (meldete 0.0.0).
**Erwartung:** Nach dem Flashen der passenden rel-3-CP-FW (`eh_cp_wifi_sta.bin`,
Commit fe99f6a = Host-Stand) sollte dieser Hang entfallen, da Host und Slave dann
denselben RPC-Stand haben. **Unbewiesen bis zum Board-Test.** Fällt der Hang nicht weg,
zuerst mit `mini.bflt` prüfen, ob RPC jetzt verarbeitet wird, dann wifi_sta debuggen.

## Ablauf am Board (nach C6-Flash + Linux-Restore)

```sh
# bFLT aufs Board bringen (z. B. via scp auf .92, oder in die rootfs/initramfs)
ip link set ethsta0 up
./wifi_sta.bflt            # verbindet mit mammutnet (SSID/PW einkompiliert)
udhcpc -i ethsta0         # IP holen
ping -c3 192.168.30.1     # Gegenstelle testen
```
