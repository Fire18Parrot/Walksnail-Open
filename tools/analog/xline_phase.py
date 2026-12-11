#!/usr/bin/env python3
"""xline_phase.py EV.bin: from an AVLIVE_DUMP capture, group gain changes into updates and test whether the
update instants drift against the video line (NTSC) so that successive lines are sampled at different
horizontal offsets. Prints the update period, and the mean update phase (within one AGC window) per line mod N."""
import sys, struct, numpy as np
b = open(sys.argv[1], 'rb').read()
n = struct.unpack_from('<I', b, 4)[0]; fl, = struct.unpack_from('<d', b, 8); t0, = struct.unpack_from('<Q', b, 16)
h0, = struct.unpack_from('<d', b, 24)
ev = np.frombuffer(b[44:44 + n * 9], dtype=np.dtype([('t', '<u8'), ('x', 'u1')]))
TICK = 250e6
t = (ev['t'] - ev['t'][0]).astype(np.float64)
gap = np.diff(t) > 1.5e-6 * TICK
st = np.concatenate([[t[0]], t[1:][gap]])
dt = np.diff(st) / TICK * 1e6
win_us = np.median(dt[(dt > 4.5) & (dt < 6)])
print('%d updates; update interval median (4.5-6 us band) %.3f us; share of intervals in that band %.2f' % (len(st), win_us, ((dt > 4.5) & (dt < 6)).mean()))
L = (st + (float(ev['t'][0]) - float(t0))) / TICK * fl - h0
line = np.floor(L); frac = L - line
win = win_us * 1e-6 * fl
print('window = %.4f line; lines per window^-1 = %.3f' % (win, 1 / win))
ph = (frac % win) / win
for k in range(12):
    m = (line % 12) == k
    z = np.mean(np.exp(2j * np.pi * ph[m]))
    print('line mod 12 = %2d: phase %.2f (concentration %.2f, n %d)' % (k, (np.angle(z) / (2 * np.pi)) % 1, abs(z), m.sum()))
