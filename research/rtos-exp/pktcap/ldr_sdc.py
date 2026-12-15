#!/usr/bin/env python3
"""Extract the loader's sigma-delta ADC PLL (sdc_pll_state) programming:
register-address table + the field records for each named state.
loader.bin: ROM container, payload at file offset 0x40 loads to VA 0x30010000 (ARM)."""
import struct
from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM

PATH = "work/gnd_extracted/loader.bin"
PAYLOAD_OFF, BASE = 0x40, 0x30010000
data = open(PATH, "rb").read()
def off2va(o): return BASE + o - PAYLOAD_OFF
def va2off(v): return v - BASE + PAYLOAD_OFF
def word(v): return struct.unpack_from("<I", data, va2off(v))[0]
def cstr(v):
    o = va2off(v); return data[o:o+48].split(b"\0")[0].decode("latin1")

# 1) register-address table at 0x3003d444 — dump a wide window, tag 0x606xxxxx
print("register table @0x3003d444:")
tbl_start = 0x3003d444
regs = []
for i in range(96):
    v = word(tbl_start + 4*i)
    tag = ""
    if 0x60600000 <= v < 0x60700000:
        tag = "  <- REG"; regs.append((tbl_start + 4*i, v))
    elif 0x3003f000 <= v < 0x30041000:
        tag = f"  <- str {cstr(v)!r}"
    print(f"  0x{tbl_start+4*i:08x}: {v:08x}{tag}")
print(f"\n{len(regs)} register addresses found; index map:")
for idx,(va,v) in enumerate(regs):
    print(f"  reg[{idx}] @0x{va:08x} = 0x{v:08x}")

# 2) name pointer table at 0x3003d46c (16 states)
print("\nstate name table @0x3003d46c:")
names = []
for i in range(16):
    p = word(0x3003d46c + 4*i)
    names.append(cstr(p))
    print(f"  [{i:2d}] {names[i]!r}")

# 3) disassemble the writer function around 0x300123fc to learn record layout
md = Cs(CS_ARCH_ARM, CS_MODE_ARM)
start = 0x300123a0
print(f"\ndisasm writer @0x{start:x} .. +0x140:")
for ins in md.disasm(data[va2off(start):va2off(start)+0x140], start):
    print(f"  0x{ins.address:08x}: {ins.mnemonic} {ins.op_str}")