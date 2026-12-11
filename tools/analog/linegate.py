#!/usr/bin/env python3
"""linegate.py RAW...: per-chain NTSC line-tone strength in 100 ms chunks of `RAW=1 chainph` dumps, keeping only
chunks where the tone is present (mean chain SNR > 8). Reports good chunks / total and, over good chunks, each chain's
median SNR and its median tone amplitude relative to chain 0 (a chain retuned away from the carrier drops out)."""
import sys, numpy as np
F = np.arange(15700, 15770, 2.0); NF = np.arange(13000, 15400, 20.0)
for fn in sys.argv[1:]:
    d = np.fromfile(fn, dtype=np.dtype([('t', '<f4'), ('g', 'u1', 4)]))
    d = d[(d['g'] != 0).all(axis=1)]
    t = d['t'].astype(np.float64) * 1e-6; g = d['g'].astype(np.float64)
    good = []; tot = 0
    for c0 in np.arange(0, t[-1] if len(t) else 0, 0.1):
        m = (t >= c0) & (t < c0 + 0.1)
        if m.sum() < 5000: continue
        tot += 1; tt = t[m][::2]; gg = g[m][::2]
        if (gg.std(axis=0) == 0).any(): continue
        Et = np.exp(-2j * np.pi * np.outer(F, tt)); En = np.exp(-2j * np.pi * np.outer(NF, tt))
        x = gg - gg.mean(axis=0)
        a = np.abs(Et @ x).max(axis=0); n = np.median(np.abs(En @ x), axis=0)
        snr = a / n
        if snr.mean() > 8: good.append((snr, a / a[0]))
    if not good: print('%-30s good 0/%d' % (fn.split('/')[-1], tot)); continue
    s = np.median([x[0] for x in good], axis=0); r = np.median([x[1] for x in good], axis=0)
    print('%-30s good %2d/%2d  SNR %s  amp/ch0 %s' % (fn.split('/')[-1], len(good), tot, ' '.join('%5.1f' % v for v in s), ' '.join('%.2f' % v for v in r)))
