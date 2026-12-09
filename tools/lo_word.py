#!/usr/bin/env python3
"""Encode / decode AR8003 LO (PLL) words as held in AR9201 baseband registers.

Format (static RE of a7_rtos, see analysis/ar8030-kinship.md section 7):
  32-bit register value v (as read with devmem / iqprobe):
    N    = v & 0xff
    frac = byte1 << 16 | byte2 << 8 | byte3      (fraction is byte-swapped)
    F    = (N + frac / 2**24) * 60 MHz   if N > 84   (5 GHz band)
         = (N + frac / 2**24) * 30 MHz   otherwise   (2.4 GHz band)
  The RTOS encoder (0x8a082e90) uses 60 MHz above 4000 MHz, 30 MHz below.
  Live LO words sit at BB 0x606800d0 .. 0x606800f8.

Usage:
  lo_word.py decode 0xaaaa2a60 [0x11115161 ...]   register value(s) -> MHz
  lo_word.py encode 5658 [5695 ...]                 MHz -> register value
  lo_word.py dump FILE      decode `devmem` lines like "0x606800D4 0xAAAA2A60"
                            or bare hex words, one per line
  lo_word.py bands          print analog / Walksnail channel tables with words
"""
import re
import sys

BANDS = {
    "Walksnail": [5660, 5695, 5735, 5770, 5805, 5839, 5878, 5914],
    "Race R": [5658, 5695, 5732, 5769, 5806, 5843, 5880, 5917],
    "Fatshark F": [5740, 5760, 5780, 5800, 5820, 5840, 5860, 5880],
    "Boscam A": [5865, 5845, 5825, 5805, 5785, 5765, 5745, 5725],
    "Boscam B": [5733, 5752, 5771, 5790, 5809, 5828, 5847, 5866],
    "Boscam E": [5705, 5685, 5665, 5645, 5885, 5905, 5925, 5945],
    "Lowband L": [5362, 5399, 5436, 5473, 5510, 5547, 5584, 5621],
}


def decode(v):
    n = v & 0xFF
    frac = ((v >> 8) & 0xFF) << 16 | ((v >> 16) & 0xFF) << 8 | (v >> 24) & 0xFF
    return (n + frac / 2 ** 24) * (60 if n > 84 else 30)


def encode(mhz):
    step = 60.0 if mhz > 4000 else 30.0
    x = mhz / step
    n = int(x)
    frac = int((x - n) * 2 ** 24)  # truncation, as the RTOS's vcvt.u32
    return (frac & 0xFF) << 24 | ((frac >> 8) & 0xFF) << 16 | ((frac >> 16) & 0xFF) << 8 | n


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    cmd, args = argv[1], argv[2:]
    if cmd == "decode":
        for a in args:
            v = int(a, 16)
            print(f"0x{v:08x}  N={v & 0xff:3d}  {decode(v):10.3f} MHz")
    elif cmd == "encode":
        for a in args:
            v = encode(float(a))
            print(f"{float(a):9.3f} MHz -> 0x{v:08x}  (decodes to {decode(v):.3f})")
    elif cmd == "dump":
        for line in open(args[0]):
            hx = re.findall(r"0x[0-9a-fA-F]+|\b[0-9a-fA-F]{8}\b", line)
            if not hx:
                continue
            addr, val = (hx[0], hx[-1]) if len(hx) > 1 else ("", hx[0])
            v = int(val, 16)
            print(f"{addr:>12} 0x{v:08x}  N={v & 0xff:3d}  {decode(v):10.3f} MHz")
    elif cmd == "bands":
        for name, chans in BANDS.items():
            print(name)
            for i, f in enumerate(chans, 1):
                print(f"  {i}: {f} MHz  0x{encode(f):08x}")
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
