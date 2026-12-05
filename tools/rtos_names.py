#!/usr/bin/env python3
"""Dump a name -> code-reference table for the A7 RTOS image.

Scans all printable NUL-terminated strings in work/a7_rtos.bin, keeps those whose
start address is materialised by a movw/movt pair in code, and reports the
nearest ARM prologue.  Output columns: func_va, ref_va, string_va, string.
"""
import re
import sys

import capstone

BASE = 0x8a000000
BIN = '/home/cynyx/Walksnail-Open/work/a7_rtos.bin'
d = open(BIN, 'rb').read()
md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_ARM)
md.skipdata = True


def build_ref_index():
    refs = {}
    last = {}
    prologues = []
    for ins in md.disasm(d, BASE):
        if ins.mnemonic == 'movw':
            m = re.match(r'(\w+), #(0x[0-9a-f]+)$', ins.op_str)
            if m:
                last[m.group(1)] = (ins.address, int(m.group(2), 16))
            continue
        if ins.mnemonic == 'movt':
            m = re.match(r'(\w+), #(0x[0-9a-f]+)$', ins.op_str)
            if m and m.group(1) in last:
                a, lo = last[m.group(1)]
                if ins.address - a <= 12:
                    va = (int(m.group(2), 16) << 16) | lo
                    refs.setdefault(va, []).append(a)
            continue
        if ins.mnemonic == 'push' and ('lr' in ins.op_str or 'pc' in ins.op_str):
            prologues.append(ins.address)
    prologues.sort()
    return refs, prologues


def func_start(addr, prologues):
    lo, hi = 0, len(prologues)
    while lo < hi:
        mid = (lo + hi) // 2
        if prologues[mid] <= addr:
            lo = mid + 1
        else:
            hi = mid
    return prologues[lo - 1] if lo else None


def main():
    refs, prologues = build_ref_index()
    out = []
    i = 0
    n = len(d)
    while i < n:
        if 0x20 <= d[i] < 0x7f:
            j = i
            while j < n and 0x20 <= d[j] < 0x7f:
                j += 1
            if j < n and d[j] == 0 and j - i >= 3:
                name = d[i:j].decode('ascii')
                va = BASE + i
                if va in refs:
                    for r in refs[va]:
                        out.append((func_start(r, prologues), r, va, name))
            i = j + 1
        else:
            i += 1
    out.sort(key=lambda t: (t[0] is None, t[0] or 0, t[1]))
    for fs, r, va, name in out:
        print('%s\t%#x\t%#x\t%s' %
              (('%#x' % fs) if fs else '?', r, va, name))
    print('total names: %d' % len(out), file=sys.stderr)


if __name__ == '__main__':
    main()
