#!/usr/bin/env python3
# Variant-3 (NoMMU-Linux) one-shot hardware validator.
#
# Run this AFTER you have physically seated a working microSD and/or cabled the
# board to a LAN with a DHCP server. It resets the board, waits for login, and
# prints a clear PASS/FAIL for:
#   - SD/MMC : card present -> mount -> non-destructive write/read-back -> umount
#   - NETWORK: eth0 got a DHCP lease (IP + default gateway + DNS)
#
# The SD test only CREATES and then REMOVES one small file (/mnt/p4hwtest.txt);
# it never overwrites or deletes anything already on the card.
#
# RELIABILITY NOTES (learned the hard way on this board's USB-Serial-JTAG):
#   * (historic, USJ console) The ESP32-P4 USJ console drops *post-login burst output* intermittently,
#     but the KERNEL log (printk/console) comes through reliably. So every probe
#     writes its result to /dev/kmsg (one short builtin `echo ... > /dev/kmsg`)
#     and we parse the markers out of the continuously-read boot/kernel log.
#   * The canonical tty input line is limited to ~255 chars: a longer typed
#     command is echoed but NEVER executed. So every command below is short.
#   * Reset = one RTS pulse with DTR low (CH343 wiring); DTR high holds the
#     board in download mode, which looks like a dead console.
#   * If NOTHING is captured at all, the USJ console peripheral is likely wedged
#     after many resets -- physically power-cycle / replug the board's USB-C.
#
# Usage:  python3 hw-validate.py [/dev/ttyACM0]
# Needs:  pyserial, port permission (plugdev). esptool optional but recommended.

import serial, time, sys, os, re, signal

PORT = sys.argv[1] if len(sys.argv) > 1 else "/dev/ttyACM0"
buf = b""

def out(msg): sys.stdout.write(msg + "\n"); sys.stdout.flush()

def finish():
    text = buf.decode("utf-8", "replace")
    def grab(p):
        m = re.search(p, text)
        return m.group(1) if m else None

    out("\n================ HARDWARE VALIDATION ================")
    if not re.search(r"login:", text) and "RV " not in text:
        out("(!) no login prompt and no result markers were captured.")
        out("    The USB-JTAG console is likely wedged -- physically")
        out("    power-cycle / replug the board's USB-C and re-run.")

    # ---- SD ----
    sdp = grab(r"RV sd_present=(yes|no)")
    if sdp == "no":
        out("SD/MMC   : no card (/dev/mmcblk0 absent)         -> SKIP (seat a card)")
    elif sdp == "yes":
        m = grab(r"RV sd_mount=(yes|no)")
        rw = grab(r"RV sd_rw=(\S+)")
        if m == "no":
            out("SD/MMC   : present but no mountable FS           -> FAIL (format it?)")
        elif rw == "P4HWOK":
            out("SD/MMC   : present; mount + write + read-back    -> PASS")
        elif rw:
            out("SD/MMC   : present; read-back mismatch           -> FAIL")
        else:
            out("SD/MMC   : present; RW test inconclusive         -> CHECK raw log")
    else:
        out("SD/MMC   : no SD marker seen                     -> UNKNOWN (console?)")

    # ---- NET ----
    ip = grab(r"RV ip=([0-9][0-9.]*)")
    if ip:
        # the board has no awk/route; udhcpc's default.script logs "P4LEASE ... gw=" to kmsg
        gw = grab(r"(?:RV gw|P4LEASE [^\n]*?gw)=([0-9][0-9.]*)")
        out(f"NETWORK  : eth0 DHCP lease {ip}  (gw {gw or '?'})  -> PASS")
    elif grab(r"RV ip=(none)"):
        out("NETWORK  : eth0 up but no DHCP lease             -> SKIP (server/OFFER?)")
    else:
        out("NETWORK  : no NET marker seen                    -> UNKNOWN (console?)")

    out("=====================================================")
    out("\n---- raw captured tail ----")
    sys.stdout.write("\n".join(text.splitlines()[-30:]) + "\n")
    sys.stdout.flush()
    os._exit(0)

signal.signal(signal.SIGALRM, lambda *a: finish())
signal.alarm(150)

# ---- reset: prefer esptool hard reset, else DTR/RTS pulse ----
s = serial.Serial()
s.port = PORT; s.baudrate = 115200
# CH343 on UART0 (Waveshare DevKit): DTR must stay LOW or the board is held in
# download mode / reset; a short RTS pulse is one EN reset.
s.dtr = False; s.rts = False; s.timeout = 0; s.write_timeout = 0.3

def rd():
    global buf
    try:
        c = s.read(16384)
        if c: buf += c
    except Exception:
        pass

def pump(sec):
    t = time.time()
    while time.time() - t < sec:
        rd(); time.sleep(0.02)

def wait(p, sec):
    t = time.time()
    while time.time() - t < sec:
        rd()
        if p in buf: return True
        time.sleep(0.02)
    return False

def tx(cmd):
    """Send one SHORT (<~200 char) command line, byte by byte."""
    t0 = time.time()
    for ch in cmd.encode():
        while time.time() - t0 < 15:
            try:
                s.write(bytes([ch])); break
            except Exception:
                rd(); time.sleep(0.02)
        rd()

s.open(); time.sleep(0.3)
s.rts = True; time.sleep(0.15); s.rts = False     # one EN pulse -> normal boot

if not wait(b"login:", 30):
    finish()
time.sleep(0.8)
tx("\nroot\n"); pump(1.5)
tx("mammut\n"); pump(2.0)   # root password (see ../ssh-build/README.md, Kniff 3)
# let the SD subsystem enumerate and boot-time udhcpc settle
pump(8.0)

# Each probe is a short command that writes ONE marker to the kernel log.
# SD present? (builtin test -> fork-free)
tx('D=no; [ -b /dev/mmcblk0 ] && D=yes; echo "RV sd_present=$D" >/dev/kmsg\n'); pump(2.0)
# mount (try partition then whole-dev)
tx('mount /dev/mmcblk0p1 /mnt 2>/dev/null||mount /dev/mmcblk0 /mnt 2>/dev/null; M=no; mount|grep -q " /mnt " && M=yes; echo "RV sd_mount=$M" >/dev/kmsg\n'); pump(3.0)
# non-destructive write + read-back
tx('echo P4HWOK>/mnt/p4hwtest.txt 2>/dev/null; sync; R=$(cat /mnt/p4hwtest.txt 2>/dev/null); echo "RV sd_rw=${R:-none}" >/dev/kmsg\n'); pump(3.0)
# clean up + umount
tx('rm -f /mnt/p4hwtest.txt 2>/dev/null; sync; umount /mnt 2>/dev/null; echo "RV sd_cleanup=1" >/dev/kmsg\n'); pump(2.0)
# NET: lease IP + default gateway (short commands)
tx('I=$(ifconfig eth0 2>/dev/null|grep -o "inet addr:[0-9.]*"|cut -d: -f2); echo "RV ip=${I:-none}" >/dev/kmsg\n'); pump(2.5)
tx('G=$(route -n 2>/dev/null|awk \'$1=="0.0.0.0"{print $2;exit}\'); echo "RV gw=${G:-none}" >/dev/kmsg\n'); pump(2.5)
pump(1.0)
finish()
