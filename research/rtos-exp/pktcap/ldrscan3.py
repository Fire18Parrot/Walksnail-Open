#!/usr/bin/env python3
"""Full picture of the loader's name->register table and the writer function."""
import struct
from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM

PATH = "work/gnd_extracted/loader.bin"
PAYLOAD_OFF, BASE = 0x40, 0x30010000
data = open(PATH, "rb").read()
def off2va(o): return BASE + o - PAYLOAD_OFF
def va2off(v): return v - BASE + PAYLOAD_OFF
def cstr(v):
    o = va2off(v); return data[o:o+48].split(b"\0")[0].decode("latin1")
def word(v): return struct.unpack_from("<I", data, va2off(v))[0]

# 1. extent of register-address table starting 0x3003d444
print("table @0x3003d444 (looking for 0x6063xxxx run):")
for i in range(64):
    v = word(0x3003d444 + 4*i)
    tag = ""
    if 0x60600000 <= v < 0x60700000: tag = "  <- REG"
    elif 0x3003f000 <= v < 0x30040000: tag = f"  <- str {cstr(v)!r}"
    print(f"  0x{0x3003d444+4*i:08x}: {v:08x}{tag}")
    if i > 40: break