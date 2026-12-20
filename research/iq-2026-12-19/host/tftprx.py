#!/usr/bin/env python3
"""tftprx.py OUTDIR [PORT] -- minimal TFTP server that accepts uploads (WRQ, octet) from the goggles."""
import os, socket, struct, sys
out = sys.argv[1]; port = int(sys.argv[2]) if len(sys.argv) > 2 else 6969
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.bind(('192.168.3.1', port))
while True:
    pkt, peer = s.recvfrom(1024)
    if struct.unpack('>H', pkt[:2])[0] != 2: continue          # WRQ only
    name = os.path.basename(pkt[2:].split(b'\0')[0].decode()) or 'upload.bin'
    t = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); t.bind(('192.168.3.1', 0)); t.settimeout(10)
    t.sendto(struct.pack('>HH', 4, 0), peer)
    n = 0; expect = 1
    with open(os.path.join(out, name), 'wb') as f:
        while True:
            d, p = t.recvfrom(4 + 65536)
            op, blk = struct.unpack('>HH', d[:4])
            if op != 3: break
            if blk == expect:
                f.write(d[4:]); n += len(d) - 4; expect = (expect + 1) & 0xffff
            t.sendto(struct.pack('>HH', 4, blk), p)
            if len(d) - 4 < 512 and blk == (expect - 1) & 0xffff: break
    print(f'received {name}: {n} bytes', flush=True)
