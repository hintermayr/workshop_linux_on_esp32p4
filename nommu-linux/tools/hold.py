#!/usr/bin/env python3
import serial, time, os, select, sys
# Holds /dev/ttyACM0 open (DTR/RTS low so the board keeps running), logs all
# RX bytes to hold_uart.log and forwards anything written into the FIFO
# uart_in (created here) to the board's UART.
# Usage: hold.py [DIR] [PORT]  (env HOLD_NO_RESET=1 skips the RTS reset pulse)
# Writes DIR/hold_uart.log, reads board input from the FIFO DIR/uart_in:
#   printf 'root\r' > DIR/uart_in
S=sys.argv[1] if len(sys.argv)>1 else os.environ.get('HOLD_DIR', '/tmp/p4hold')
PORT=sys.argv[2] if len(sys.argv)>2 else '/dev/ttyACM0'
os.makedirs(S, exist_ok=True)
s=serial.Serial(); s.port=PORT; s.baudrate=115200; s.timeout=0.2
s.dtr=False; s.rts=False; s.open(); time.sleep(0.3)
if os.environ.get('HOLD_NO_RESET') != '1':
    s.rts=True; time.sleep(0.15); s.rts=False     # ein EN-Puls -> normaler Boot
fifo=S+'/uart_in'
if not os.path.exists(fifo): os.mkfifo(fifo)
fd=os.open(fifo, os.O_RDONLY|os.O_NONBLOCK)
f=open(S+'/hold_uart.log','ab')
while True:
    d=s.read(4096)
    if d: f.write(d); f.flush()
    r,_,_=select.select([fd],[],[],0)
    if r:
        try: w=os.read(fd,4096)
        except BlockingIOError: w=b''
        if w:
            for i in range(0,len(w),16):   # gentle pacing for the tiny RX FIFO path
                s.write(w[i:i+16]); s.flush(); time.sleep(0.01)
