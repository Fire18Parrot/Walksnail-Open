#!/usr/bin/env python3
"""Decode loader field-record table used by writer @0x300123ec.
Record (12B): bank i16, index i16, reg_idx i16, shift i16, width i16, value i16.
Writer: finds record matching (r0=bank, r1=index), RMWs reg_table[reg_idx]."""
import struct

PATH = "work/gnd_extracted/loader.bin"
PAYLOAD_OFF, BASE = 0x40, 0x30010000
data = open(PATH, "rb").read()
def off2va(o): return BASE + o - PAYLOAD_OFF
def va2off(v): return v - BASE + PAYLOAD_OFF
def word(v): return struct.unpack_from("<I", data, va2off(v))[0]
def i16(v): return struct.unpack_from("<h", data, va2off(v))[0]
def cstr(v):
    o = va2off(v); return data[o:o+48].split(b"\0")[0].decode("latin1")

# literal pool words for the writer
rec_base = word(0x3001246c)
reg_base = word(0x30012470)
print(f"record table base = 0x{rec_base:08x}")
print(f"reg table base    = 0x{reg_base:08x}")

# dump reg table (64 entries), annotate strings
print(f"\nreg table @0x{reg_base:08x}:")
for i in range(64):
    v = word(reg_base + 4*i)
    tag = ""
    if 0x60600000 <= v < 0x60700000: tag = "  <- REG"
    elif 0x30000000 <= v < 0x30100000:
        try: tag = f"  <- {cstr(v)!r}"
        except Exception: pass
    print(f"  [{i:2d}] 0x{reg_base+4*i:08x}: {v:08x}{tag}")

# dump record table, 64 records
print(f"\nrecord table @0x{rec_base:08x} (bank,index,reg_idx,shift,width,value):")
for i in range(64):
    a = rec_base + 12*i
    bank, idx, ridx, sh, wd, val = (i16(a+0), i16(a+2), i16(a+4), i16(a+6), i16(a+8), i16(a+10))
    reg = word(reg_base + 4*ridx) if 0 <= ridx < 64 else None
    regtag = f" -> {reg:08x}" if reg and 0x60600000 <= reg < 0x60700000 else (" -> ?" if reg else "")
    print(f"  [{i:2d}] bank={bank:3d} idx={idx:3d} reg={ridx:2d}{regtag} bits[{sh}:{sh+wd}] val={val:#x}")

# find all BL calls to 0x300123ec
print("\nBL callers of 0x300123ec:")
target = 0x300123ec
for off in range(PAYLOAD_OFF, len(data)-4, 4):
    w, = struct.unpack_from("<I", data, off)
    # BL: top nibble 0xA/0xB (101S), imm24 in low bits
    if (w >> 28) in (0xA, 0xB):
        imm = w & 0x00FFFFFF
        if imm & 0x800000: imm -= 0x1000000
        src = off2va(off)
        dst = src + 8 + imm*4
        if dst == target:
            print(f"  bl 0x{dst:08x} from 0x{src:08x} (file 0x{off:06x})")