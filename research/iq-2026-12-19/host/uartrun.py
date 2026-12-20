#!/usr/bin/env python3
"""uartrun.py CMD SECONDS LOGFILE -- send CMD to the goggles UART and log everything for SECONDS."""
import serial, sys, time
s = serial.Serial('/dev/ttyUSB0', 115200, timeout=0.3)
s.read(65536); s.write((sys.argv[1] + '\n').encode())
end = time.time() + float(sys.argv[2])
with open(sys.argv[3], 'ab') as f:
    while time.time() < end:
        d = s.read(4096)
        if d: f.write(d); f.flush()
