#!/usr/bin/env python3
"""linesnr.py RAW...: per-chain video line-rate strength from `RAW=1 chainph` dumps (float32 t_us, 4x uint8 gain).
For each chain: peak |DFT| over 15500-15800 Hz (covers PAL 15625 and NTSC 15734) divided by the median |DFT| over
12-19 kHz (noise floor). Also the correlation of each chain with chain 408hi at the best lag (sign shows slope side)."""
import sys, numpy as np
for fn in sys.argv[1:]:
    d = np.fromfile(fn, dtype=np.dtype([('t', '<f4'), ('g', 'u1', 4)]))
    d = d[(d['g'] != 0).all(axis=1)]                     # drop the all-chain 0 dropouts (receiver not in RX)
    if len(d) < 1000: print('%-28s n=%6d  (no valid samples)' % (fn.split('/')[-1], len(d))); continue
    t = d['t'].astype(np.float64) * 1e-6; g = d['g'].astype(np.float64)
    fs = np.arange(12000, 19000, 5.0)
    E = np.exp(-2j * np.pi * np.outer(fs, t[::4]))
    out = []
    for c in range(4):
        x = g[::4, c] - g[:, c].mean()
        a = np.abs(E @ x)
        band = (fs >= 15500) & (fs <= 15800)
        k = np.argmax(np.where(band, a, 0))
        out.append('%5.1fx@%.0f' % (a[k] / np.median(a), fs[k]))
    cc = [np.corrcoef(g[:, 0], g[:, c])[0, 1] if g[:, c].std() > 0 and g[:, 0].std() > 0 else 0 for c in range(4)]
    print('%-28s n=%6d  line SNR: %s  corr vs ch0: %s' % (fn.split('/')[-1], len(d), '  '.join(out), ' '.join('%+.2f' % x for x in cc)))
