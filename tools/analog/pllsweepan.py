#!/usr/bin/env python3
"""pllsweepan.py RAW: per register, NTSC line-tone SNR of chain pair A (chains 0+1) and pair B (chains 2+3) in the
normal and the written phase. Flags registers where one pair loses the tone (ratio < 0.3) and the other keeps it."""
import sys, numpy as np
F = np.arange(15700, 15770, 2.0); NF = np.arange(13000, 15400, 20.0)
d = np.fromfile(sys.argv[1], dtype=np.dtype([('t', '<f4'), ('g', 'u1', 4), ('reg', 'u1'), ('ph', 'u1'), ('pad', '<u2')]))
d = d[(d['g'] != 0).all(axis=1)]
def snr(m):
    if m.sum() < 2000: return np.array([np.nan, np.nan])
    t = d['t'][m].astype(float) * 1e-6; g = d['g'][m].astype(float)
    x = np.stack([g[:, 0] + g[:, 1], g[:, 2] + g[:, 3]], 1); x -= x.mean(0)
    if (x.std(0) == 0).any(): return np.array([0.0, 0.0])
    a = np.abs(np.exp(-2j * np.pi * np.outer(F, t)) @ x).max(0); n = np.median(np.abs(np.exp(-2j * np.pi * np.outer(NF, t)) @ x), 0)
    return a / n
hits = []
for r in np.unique(d['reg']):
    s0 = snr((d['reg'] == r) & (d['ph'] == 0)); s1 = snr((d['reg'] == r) & (d['ph'] == 1))
    q = s1 / s0
    line = 'reg %02x  normal A %5.1f B %5.1f   written A %5.1f B %5.1f   ratio A %.2f B %.2f' % (r, *s0, *s1, *q)
    if s0.min() > 8 and ((q[0] < 0.3) != (q[1] < 0.3)): hits.append(line)
    if '-v' in sys.argv or s0.min() > 8 and q.min() < 0.5: print(line)
print('\n== one pair lost, other kept ==\n' + ('\n'.join(hits) or 'none'))
