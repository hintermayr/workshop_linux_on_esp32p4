#!/usr/bin/env python3
# Usage: tscap.py OUTFILE SECONDS [PORT] -- resets the board (RTS pulse) and logs every
# console line with host time; for kernel lines also the latency vs. the kernel stamp.
import serial, time, re, sys
s = serial.Serial(); s.port=sys.argv[3] if len(sys.argv)>3 else '/dev/ttyACM0'; s.baudrate=115200; s.timeout=0.05
s.dtr=False; s.rts=False; s.open(); time.sleep(0.3); s.rts=True; time.sleep(0.15); s.rts=False
t0=time.time(); buf=b''; out=open(sys.argv[1],'w'); kstart=None
while time.time()-t0 < float(sys.argv[2]):
    c=s.read(4096)
    if not c: continue
    now=time.time()-t0; buf+=c
    while b'\n' in buf:
        line,buf=buf.split(b'\n',1); txt=line.decode('latin1').rstrip('\r')
        m=re.match(r'.*?\[\s*(\d+\.\d+)\]', txt)
        note=''
        if m:
            k=float(m.group(1))
            if kstart is None: kstart=now-k
            note=' lat=%+.1fs' % (now-k-kstart)
        out.write('%6.2f%s | %s\n' % (now, note, txt[:90])); out.flush()
