#!/usr/bin/env python3
"""Dump the sdc_pll_state pointer table's strings and disassemble referencing code."""
import struct
from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM

PATH = "work/gnd_extracted/loader.bin"
PAYLOAD_OFF, BASE = 0x40, 0x30010000
data = open(PATH, "rb").read()
def off2va(o): return BASE + o - PAYLOAD_OFF
def va2off(v): return v - BASE + PAYLOAD_OFF
def cstr(v):
    o = va2off(v)
    return data[o:o+48].split(b"\0")[0].decode("latin1")

# 1. table strings
print("pointer table @0x3003d46c:")
for i in range(16):
    p = struct.unpack_from("<I", data, va2off(0x3003d46c + 4*i))[0]
    print(f"  [{i:2d}] 0x{p:08x} -> {cstr(p)!r}")

# 2. what is at 0x3003d444 (the literal hit) — words + strings
print("\nwords @0x3003d444:")
for i in range(12):
    w = struct.unpack_from("<I", data, va2off(0x3003d444 + 4*i))[0]
    extra = ""
    if 0x30040000 <= w < 0x30041000:
        extra = f"  -> {cstr(w)!r}"
    print(f"  0x{0x3003d444 + 4*i:08x}: {w:08x}{extra}")

# 3. exact literal hits for table base and sdc_pll_state string
print("\nexact refs to 0x3003d46c / 0x300401ba / 0x3003d444:")
for o in range(PAYLOAD_OFF, PAYLOAD_OFF + 0x3f84c - 4, 4):
    v = struct.unpack_from("<I", data, o)[0]
    if v in (0x3003d46c, 0x300401ba, 0x3003d444):
        print(f"  file 0x{o:x} (VA 0x{off2va(o):x}) -> 0x{v:08x}")

# 4. disassemble around VA 0x30012470 (file 0x24b0)
md = Cs(CS_ARCH_ARM, CS_MODE_ARM)
start_o = 0x24b0 - 0x60
print(f"\ndisasm VA 0x{off2va(start_o):x} .. +0x120:")
for ins in md.disasm(data[start_o:start_o+0x1e0], off2va(start_o)):
    mark = " <<<" if ins.address <= 0x30012470 < ins.address + 4 and ins.mnemonic != "nop" else ""
    print(f"  0x{ins.address:08x}: {ins.mnemonic} {ins.op_str}{mark}")