#!/usr/bin/env python3
"""Find loader.bin code that references the sdc_pll_state string/table and dump the table.
loader.bin: ROM container, payload at file offset 0x40 loads to VA 0x30010000 (ARM mode)."""
import struct, sys
from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM

PATH = "work/gnd_extracted/loader.bin"
PAYLOAD_OFF, BASE = 0x40, 0x30010000
data = open(PATH, "rb").read()
plen = struct.unpack_from("<I", data, 0x10)[0]
print(f"payload len 0x{plen:x}, file 0x{len(data):x}")

def off2va(o): return BASE + o - PAYLOAD_OFF
def va2off(v): return v - BASE + PAYLOAD_OFF

# targets of interest
targets = {
    0x300401ba: "sdc_pll_state str",
    0x30040434: "pll2_state str",
    0x3003f286: "Enter pll init str",
    0x3003d46c: "sdc_pll_state table (handoff)",
}
# scan payload for 32-bit LE words pointing at/near targets
hits = []
for o in range(PAYLOAD_OFF, PAYLOAD_OFF + plen - 4, 4):
    v = struct.unpack_from("<I", data, o)[0]
    for t, name in targets.items():
        if abs(v - t) < 0x400:
            hits.append((o, v, name))
print(f"\n{len(hits)} literal hits:")
for o, v, name in hits[:40]:
    print(f"  file 0x{o:x} (VA 0x{off2va(o):x}) -> 0x{v:08x}  ~{name}")

# dump the table region around 0x3003d46c
tva = 0x3003d46c
to = va2off(tva)
print(f"\ntable region at VA 0x{tva:x} (file 0x{to:x}):")
md = Cs(CS_ARCH_ARM, CS_MODE_ARM)
md.detail = False
# dump 0x80 bytes as words
for i in range(0, 0x80, 4):
    w = struct.unpack_from("<I", data, to + i)[0]
    print(f"  0x{tva + i:08x}: {w:08x}")

# find string contents at each string VA
for sva in (0x300401ba, 0x30040434, 0x3003f286):
    so = va2off(sva)
    s = data[so:so+40].split(b"\0")[0]
    print(f"str @0x{sva:x}: {s!r}")