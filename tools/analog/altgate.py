#!/usr/bin/env python3
"""altgate.py RAW...: for `ALT=OFF=VAL RAW=1 chainph` dumps (t < 0 marks samples taken while the ALT slot was
switched). Per 100 ms chunk and chain: NTSC line-tone SNR. Keeps chunk pairs (normal, switched) whose normal
chunk has the tone (mean SNR > 8) and prints, per chain, median SNR normal vs switched and the ratio. A slot that
tunes some chains shows a ratio well below 1 on those chains only."""
import sys, numpy as np
F = np.arange(15700, 15770, 2.0); NF = np.arange(13000, 15400, 20.0)
def snr(tt, gg):
    if len(tt) < 4000 or (gg.std(axis=0) == 0).any(): return None
    x = gg - gg.mean(axis=0)
    a = np.abs(np.exp(-2j * np.pi * np.outer(F, tt)) @ x).max(axis=0)
    n = np.median(np.abs(np.exp(-2j * np.pi * np.outer(NF, tt)) @ x), axis=0)
    return a / n
for fn in sys.argv[1:]:
    d = np.fromfile(fn, dtype=np.dtype([('t', '<f4'), ('g', 'u1', 4)]))
    d = d[(d['g'] != 0).all(axis=1)]
    sw = d['t'] < 0; t = np.abs(d['t'].astype(np.float64)) * 1e-6; g = d['g'].astype(np.float64)
    k = (t / 0.1).astype(int); pairs = []
    for c in range(0, k.max(), 2):
        m0 = (k == c) & ~sw; m1 = (k == c + 1) & sw
        a = snr(t[m0][::2], g[m0][::2]); b = snr(t[m1][::2], g[m1][::2])
        if a is not None and a.mean() > 8: pairs.append((a, b if b is not None else np.zeros(4)))
    if not pairs: print('%-34s no good pairs' % fn.split('/')[-1]); continue
    A = np.median([p[0] for p in pairs], axis=0); B = np.median([p[1] for p in pairs], axis=0)
    print('%-34s pairs %2d  normal %s  switched %s  ratio %s' % (fn.split('/')[-1], len(pairs), ' '.join('%5.1f' % v for v in A), ' '.join('%5.1f' % v for v in B), ' '.join('%.2f' % v for v in B / A)))
