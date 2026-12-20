import serial, sys, time
s = serial.Serial('/dev/ttyUSB0', 115200, timeout=0.3)
cmd = sys.argv[1] if len(sys.argv) > 1 else ''
wait = float(sys.argv[2]) if len(sys.argv) > 2 else 2
s.read(65536)
s.write((cmd + '\n').encode())
end = time.time() + wait; out = b''
while time.time() < end:
    d = s.read(4096)
    if d: out += d; end = max(end, time.time() + 0.5)
sys.stdout.write(out.decode('utf-8', 'replace'))
