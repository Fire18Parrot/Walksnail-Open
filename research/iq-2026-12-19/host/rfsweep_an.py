#!/usr/bin/env python3
"""rfsweep_an.py OUT -- flag RF-sweep trials whose chain response departs from the running baseline.
Metrics per trial: pair mean difference D = mean(c0,c1) - mean(c2,c3), pair activity ratio A = log(ch01/ch23),
overall level M and activity. Flags |robust z| > 5 against a +-40-trial running median/MAD; also held/not-held."""
import sys, re, numpy as np
rows = []
for l in open(sys.argv[1], errors='replace'):
    m = re.match(r'([0-9a-f]{2}) (\d) ([0-9a-f]{2})>([0-9a-f]{2}) rb ([0-9a-f]{2})/([0-9a-f]{2}) rs ([0-9a-f]{2})\s+ch\s+(\d+)\s+(\d+)\s+(\d+)\s+(\d+)\s+mean\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)', l)
    if m: g = m.groups(); rows.append((int(g[0],16), int(g[1]), g[2], g[3], g[4], g[5], g[6], *map(float, g[7:])))
    elif 'DEAD' in l or 'NO-PROG' in l or 'MAX-REST' in l: print('  ', l.strip())
print(len(rows), 'trials')
ch = np.array([r[7:11] for r in rows]); mn = np.array([r[11:15] for r in rows])
D = mn[:, :2].mean(1) - mn[:, 2:].mean(1); A = np.log((ch[:, 0] + ch[:, 1] + 1) / (ch[:, 2] + ch[:, 3] + 1))
M = mn.mean(1); T = np.log(ch.sum(1) + 1)
def rz(x, w=40):
    z = np.zeros_like(x)
    for i in range(len(x)):
        s = x[max(0, i-w):i+w+1]; med = np.median(s); mad = np.median(np.abs(s - med)) * 1.4826 + 1e-9; z[i] = (x[i] - med) / mad
    return z
Z = np.c_[rz(D), rz(A), rz(M), rz(T)]
for i, r in enumerate(rows):
    held = r[4] == r[3] and r[5] == r[3]
    if np.abs(Z[i]).max() > 5:
        print(f'{r[0]:02x} bit {r[1]} {r[2]}>{r[3]} {"held" if held else "rb "+r[4]+"/"+r[5]} rs {r[6]}  z D {Z[i,0]:+6.1f} A {Z[i,1]:+6.1f} M {Z[i,2]:+6.1f} T {Z[i,3]:+6.1f}  ch {" ".join(str(int(x)) for x in r[7:11])} mean {" ".join(f"{x:.1f}" for x in r[11:15])}')
nh = [f'{r[0]:02x}' for r in rows if not (r[4] == r[3] and r[5] == r[3])]
print('registers whose writes did not hold:', ' '.join(sorted(set(nh))))
