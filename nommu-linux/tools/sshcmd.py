#!/usr/bin/env python3
# Run an arbitrary remote command over SSH with password login via a pty.
#   sshcmd.py HOST PW 'remote command'
# Prints the remote output (between markers). Exit 0 only if login marker seen.
import os, sys, pty, select, time

HOST = sys.argv[1] if len(sys.argv) > 1 else "192.168.30.92"
PW   = sys.argv[2] if len(sys.argv) > 2 else "mammut"
CMD  = sys.argv[3] if len(sys.argv) > 3 else "uname -a"
REMOTE_CMD = "echo P4_SSH_LOGIN_OK; " + CMD

argv = ["ssh",
        "-o", "StrictHostKeyChecking=no",
        "-o", "UserKnownHostsFile=/dev/null",
        "-o", "GlobalKnownHostsFile=/dev/null",
        "-o", "PreferredAuthentications=password",
        "-o", "PubkeyAuthentication=no",
        "-o", "ConnectTimeout=40",
        "-o", "NumberOfPasswordPrompts=1",
        f"root@{HOST}", REMOTE_CMD]

pid, fd = pty.fork()
if pid == 0:
    os.execvp("ssh", argv)
    os._exit(127)

buf = b""
sent_pw = False
deadline = time.time() + 40
while time.time() < deadline:
    r, _, _ = select.select([fd], [], [], 0.5)
    if fd in r:
        try:
            data = os.read(fd, 4096)
        except OSError:
            break
        if not data:
            break
        buf += data
        low = buf.lower()
        if (not sent_pw) and (b"password:" in low or b"passwort:" in low):
            os.write(fd, (PW + "\n").encode())
            sent_pw = True
    try:
        wpid, _ = os.waitpid(pid, os.WNOHANG)
        if wpid == pid:
            time.sleep(0.3)
            r, _, _ = select.select([fd], [], [], 0.5)
            if fd in r:
                try: buf += os.read(fd, 65536)
                except OSError: pass
            break
    except OSError:
        break

text = buf.decode("utf-8", "replace")
# strip the ssh warnings/noise for readability
for line in text.splitlines():
    low = line.lower()
    if any(k in low for k in ("warning", "post-quantum", "decrypt later",
                              "may need to be upgraded", "openssh.com/pq",
                              "known hosts", "password:")):
        continue
    print(line)
sys.exit(0 if "P4_SSH_LOGIN_OK" in text else 1)
