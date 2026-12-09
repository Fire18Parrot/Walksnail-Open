#!/usr/bin/env python3
"""Print an sdk_obs record (examples/stepobs.c) dumped from the goggles.

  on the goggles:  memtool dump 0x8e800000 0x6100 > /tmp/obs.bin
  here:            obs_report.py obs.bin [--all]

Lists the words that changed during the hold, the fenced writes, and statistics of the
back-to-back capture (distinct values, adjacent changes, bit activity). A sample tap shows up
as a word that changes on most reads with many distinct values; AGC/level words change rarely.
"""
import struct, sys

def main():
    d = open(sys.argv[1], 'rb').read()
    magic, seq, ms, restart, nw, rounds, cap_off, err = struct.unpack_from('<8I', d, 0)
    if magic != 0x3153424f: raise SystemExit(f'not an sdk_obs record (magic {magic:#x})')
    t = struct.unpack_from('<6I', d, 0x20); tpm, = struct.unpack_from('<I', d, 0x38)
    t0, t1, t2 = (t[0] | t[1] << 32, t[2] | t[3] << 32, t[4] | t[5] << 32)
    print(f'sdk_obs #{seq}: {ms} ms requested, restart={restart}, writes={nw}, error={err}')
    if err: return
    print(f'  hold {(t2 - t0) / tpm:.2f} ms: watch {(t1 - t0) / tpm:.2f} ms ({rounds} rounds of 512 words, '
          f'{(t1 - t0) / max(rounds, 1) / 512:.0f} ticks/read), capture {(t2 - t1) / tpm:.2f} ms')
    for i in range(nw):
        off, val, mask, before, rb = struct.unpack_from('<5I', d, 0x40 + 20 * i)
        print(f'  write {off:03x} = {val:08x}/{mask:08x}: before {before:08x}, read back {rb:08x}'
              f'{"" if rb == (before & ~mask) | (val & mask) else "  (did not stick)"}')
    print('  words that changed (offset, changes/rounds, toggled bits, first, last):')
    for i in range(512):
        first, last, ch, tg = struct.unpack_from('<4I', d, 0x100 + 16 * i)
        if ch or '--all' in sys.argv:
            print(f'    {4 * i:03x}  {ch:6d}/{rounds:<6d} {tg:08x}  {first:08x} {last:08x}')
    cap = struct.unpack_from('<4096I', d, 0x2100)
    adj = sum(a != b for a, b in zip(cap, cap[1:]))
    bits = [sum((v >> b) & 1 for v in cap) for b in range(32)]
    act = ''.join('x' if 0 < n < len(cap) else '.' for n in reversed(bits))
    print(f'  capture {cap_off:03x}: {len(set(cap))} distinct values, {adj}/4095 adjacent changes')
    print(f'    active bits (31..0): {act}')

if __name__ == '__main__': main()
