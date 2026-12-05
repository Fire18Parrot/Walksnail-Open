#!/usr/bin/env python3
"""Map FreeRTOS/A7 image string names to code references and function starts.

The a7_rtos payload is a raw ARM binary linked at 0x8a000000.  Named functions
are not in a symbol table, so we locate them through the movw/movt instruction
pairs that materialise the address of their name string, then scan backwards for
an ARM function prologue.

Usage:
  rtosmap.py NAME [NAME ...]        # report refs for the given strings
  rtosmap.py --file names.txt       # one name per line
"""
import argparse
import re
import sys

import capstone

BASE = 0x8a000000
BIN = '/home/cynyx/Walksnail-Open/work/a7_rtos.bin'
d = open(BIN, 'rb').read()
md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_ARM)
md.skipdata = True


def build_ref_index():
    """Return (refs, prologues): refs maps target VA -> list of code VAs."""
    refs = {}
    last = {}
    prologues = []
    for ins in md.disasm(d, BASE):
        t = '%s %s' % (ins.mnemonic, ins.op_str)
        m = re.match(r'movw\s+(\w+), #(0x[0-9a-f]+)$', t)
        if m:
            last[m.group(1)] = (ins.address, int(m.group(2), 16))
            continue
        m = re.match(r'movt\s+(\w+), #(0x[0-9a-f]+)$', t)
        if m:
            r = m.group(1)
            if r in last:
                a, lo = last[r]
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


def find_strings(name):
    b = name.encode()
    out = []
    i = 0
    while True:
        i = d.find(b, i)
        if i < 0:
            return out
        out.append(BASE + i)
        i += 1


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('names', nargs='*')
    ap.add_argument('--file')
    args = ap.parse_args()
    names = list(args.names)
    if args.file:
        with open(args.file) as f:
            names += [ln.strip() for ln in f if ln.strip() and not ln.startswith('#')]

    refs, prologues = build_ref_index()
    for name in names:
        vas = find_strings(name)
        if not vas:
            print('%-44s  (string not found)' % name)
            continue
        for va in vas:
            rs = refs.get(va, [])
            if not rs:
                print('%-44s  str@%#x  (no movw/movt ref)' % (name, va))
                continue
            for a in rs:
                fs = func_start(a, prologues)
                print('%-44s  str@%#x  ref@%#x  func~%s' %
                      (name, va, a, ('%#x' % fs) if fs else '?'))


if __name__ == '__main__':
    main()
