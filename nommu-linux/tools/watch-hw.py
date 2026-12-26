#!/usr/bin/env python3
# Bounded background watcher for variant-3 bring-up.
#
# WARNING (learned 2026-12-18): this watcher RESETS the board between polls, and
# MANY repeated USB-Serial-JTAG resets EXHAUST the P4's USJ console peripheral --
# after a few dozen the console output goes permanently silent until a physical
# power-cycle/replug (the host-side USB reset does NOT recover it). Prefer the
# one-shot tools/hw-validate.py (reset once, validate, exit). Only use this
# watcher with a generous poll interval and a short budget, and expect to
# power-cycle afterwards.
#
# Polls the board for (a) a newly-seated microSD (/dev/mmcblk0) or (b) a DHCP
# lease on eth0, resetting between polls so a hot-inserted card re-enumerates.
# On the FIRST detection of either it runs the full tools/hw-validate.py and
# exits; otherwise it exits when the time budget runs out. The first clean boot
# capture is saved to nommu-linux/logs/boot-latest.txt as honest real-log
# evidence. All activity is appended to nommu-linux/logs/watch-hw.log.
#
# Usage:  python3 tools/watch-hw.py [/dev/ttyACM0] [budget_minutes]
# Gentle by design: ~180 s between resets.

import serial, time, sys, os, subprocess, re

PORT   = sys.argv[1] if len(sys.argv) > 1 else "/dev/ttyACM0"
BUDGET = (int(sys.argv[2]) if len(sys.argv) > 2 else 40) * 60
INTERVAL = 180

HERE   = os.path.dirname(os.path.abspath(__file__))
ROOT   = os.path.dirname(HERE)                      # nommu-linux/
LOGDIR = os.path.join(ROOT, "logs"); os.makedirs(LOGDIR, exist_ok=True)
WLOG   = os.path.join(LOGDIR, "watch-hw.log")
BOOT   = os.path.join(LOGDIR, "boot-latest.txt")
RESULT = os.path.join(LOGDIR, "hw-validate-result.txt")
VALID  = os.path.join(HERE, "hw-validate.py")

def log(m):
    line = time.strftime("%H:%M:%S ") + m
    with open(WLOG, "a") as f: f.write(line + "\n")
    print(line); sys.stdout.flush()

def one_cycle(save_boot):
    """Reset, boot, log in, probe presence. Returns (sd_present, net_ip|None, text)."""
    buf = b""
    s = serial.Serial(); s.port = PORT; s.baudrate = 115200
    s.dtr = False; s.rts = False; s.timeout = 0; s.write_timeout = 0.3
    s.open()
    def rd():
        nonlocal buf
        try:
            c = s.read(16384)
            if c: buf += c
        except Exception: pass
    def wait(p, sec):
        t = time.time()
        while time.time() - t < sec:
            rd()
            if p in buf: return True
            time.sleep(0.02)
        return False
    def pump(sec):
        t = time.time()
        while time.time() - t < sec: rd(); time.sleep(0.02)
    def tx(c):
        t0 = time.time()
        for ch in c:
            while time.time() - t0 < 12:
                try: s.write(bytes([ch])); break
                except Exception: rd(); time.sleep(0.02)
            rd()
    # reset + boot
    s.setDTR(False); s.setRTS(True); time.sleep(0.15); s.setRTS(False)
    got_login = wait(b"login:", 25)
    boot_text = buf.decode("utf-8", "replace")
    if save_boot and got_login:
        with open(BOOT, "w") as f: f.write(boot_text)
        log(f"saved boot capture -> {BOOT} ({len(boot_text)} bytes)")
    if not got_login:
        s.close(); return (False, None, boot_text)
    time.sleep(1.0); s.setDTR(True); time.sleep(0.5)
    tx(b"\nroot\n"); pump(2.0)
    pump(8.0)                                       # let udhcpc + mmc settle
    buf = b""
    # Emit tokens from shell variables: the echoed command shows the unexpanded
    # $P / ${IP:-none}, so only the board's real output carries the resolved
    # value -- the terminal's command echo cannot cause a false positive.
    tx(b'P=absent; [ -b /dev/mmcblk0 ] && P=present; '
       b'IP=$(ifconfig eth0 2>/dev/null | grep -o "inet addr:[0-9.]*" | cut -d: -f2); '
       b'echo "RESULT_SDPRESENT=$P RESULT_NETIP=${IP:-none}"\n')
    pump(3.0)
    text = buf.decode("utf-8", "replace")
    s.close()
    sd = re.search(r"RESULT_SDPRESENT=present", text) is not None
    m = re.search(r"RESULT_NETIP=([0-9][0-9.]*)", text)
    ip = m.group(1) if m else None
    return (sd, ip, text)

def run_validation():
    log("detection! closing watcher port and running hw-validate.py ...")
    time.sleep(2)
    try:
        r = subprocess.run([sys.executable, VALID, PORT],
                           capture_output=True, text=True, timeout=140)
        out = r.stdout + ("\n[stderr]\n" + r.stderr if r.stderr else "")
    except Exception as e:
        out = f"hw-validate.py failed to run: {e}"
    with open(RESULT, "w") as f: f.write(out)
    log(f"validation complete -> {RESULT}")
    print("\n" + "=" * 60 + "\n" + out)

def main():
    log(f"watch-hw start: port={PORT} budget={BUDGET//60}min interval={INTERVAL}s")
    t_end = time.time() + BUDGET
    first = True
    while time.time() < t_end:
        try:
            sd, ip, _ = one_cycle(save_boot=first)
        except Exception as e:
            log(f"cycle error: {e}"); sd, ip = False, None
        first = False
        log(f"poll: SD={'present' if sd else 'absent'}  eth0={ip or 'no-lease'}")
        if sd or ip:
            run_validation()
            log("watcher done (hardware detected)."); return
        # sleep the interval, but don't overrun the budget
        nap = min(INTERVAL, max(1, int(t_end - time.time())))
        if nap <= 1: break
        time.sleep(nap)
    log("watcher done (budget elapsed, nothing detected). Re-run when ready.")

if __name__ == "__main__":
    main()
