#!/usr/bin/env python3
"""Minimal ARM/Thumb disassembler for the Walksnail-Open firmware work.

Usage:
  armdis.py <file> <va> <size> [--thumb] [--base VA] [--raw-offset OFF]

For ELF files the virtual address is mapped through PT_LOAD segments.
For raw binaries pass --base (load address) and --raw-offset (file offset of
that load address, default 0).
"""
import argparse
import sys

from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM, CS_MODE_THUMB, CS_MODE_LITTLE_ENDIAN
from elftools.elf.elffile import ELFFile


def read_va(path, va, size, raw_offset=0, base=None):
    with open(path, 'rb') as f:
        data = f.read()
    if base is not None:
        off = raw_offset + (va - base)
        return data[off:off + size]
    with open(path, 'rb') as f:
        e = ELFFile(f)
        for seg in e.iter_segments():
            if seg['p_type'] != 'PT_LOAD':
                continue
            start = seg['p_vaddr']
            end = start + seg['p_filesz']
            if start <= va < end:
                off = seg['p_offset'] + (va - start)
                return data[off:off + size]
    raise SystemExit('VA 0x%x is not inside a PT_LOAD segment of %s' % (va, path))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('file')
    ap.add_argument('va', type=lambda x: int(x, 0))
    ap.add_argument('size', type=lambda x: int(x, 0))
    ap.add_argument('--thumb', action='store_true')
    ap.add_argument('--base', type=lambda x: int(x, 0))
    ap.add_argument('--raw-offset', type=lambda x: int(x, 0), default=0)
    args = ap.parse_args()

    mode = CS_MODE_THUMB if args.thumb else CS_MODE_ARM
    md = Cs(CS_ARCH_ARM, mode | CS_MODE_LITTLE_ENDIAN)
    code = read_va(args.file, args.va, args.size, args.raw_offset, args.base)
    for ins in md.disasm(code, args.va):
        print('0x%08x:\t%-10s\t%s' % (ins.address, ins.bytes.hex(), '%s %s' % (ins.mnemonic, ins.op_str)))


if __name__ == '__main__':
    main()
