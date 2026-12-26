#!/usr/bin/env python3
# Non-interactive SSH password login via a pty (no sshpass/paramiko needed).
# Spawns ssh to the board, feeds the password at the prompt, runs a remote
# command, prints everything. Exit 0 only if the login marker came back.
import os, sys, pty, select, time

HOST = sys.argv[1] if len(sys.argv) > 1 else "192.168.30.222"
PW   = sys.argv[2] if len(sys.argv) > 2 else "mammut"
REMOTE_CMD = "echo P4_SSH_LOGIN_OK; uname -a; id; uptime"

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
deadline = time.time() + 30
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
            buf += b"\n[pw-sent]\n"
    try:
        wpid, _ = os.waitpid(pid, os.WNOHANG)
        if wpid == pid:
            # drain remainder
            time.sleep(0.3)
            r, _, _ = select.select([fd], [], [], 0.5)
            if fd in r:
                try: buf += os.read(fd, 65536)
                except OSError: pass
            break
    except OSError:
        break

text = buf.decode("utf-8", "replace")
print("===== SSH SESSION OUTPUT =====")
print(text)
print("===== END =====")
if "P4_SSH_LOGIN_OK" in text:
    print("RESULT: LOGIN_SUCCESS")
    sys.exit(0)
else:
    print("RESULT: LOGIN_FAILED_OR_NO_REACH")
    sys.exit(1)
