#!/usr/bin/env python3
"""linefold_gc.py FILES... -- fold wo-gcap gain captures at the NTSC line rate (searched 15728-15741 Hz) into
64 phase bins, using only samples that are within 12 us of a gain change (skips TX-slot gaps). Reports the best
line rate and the fold contrast: std of the bin means over the noise of a bin mean (a z-score; ~1 = no video)."""
import sys, numpy as np
for fn in sys.argv[1:]:
    d = np.fromfile(fn, np.uint32); ps = float(d[0]); ev = d[1:].reshape(-1, 2)
    t = ev[:, 0] * ps * 1e-12; x = ev[:, 1].astype(float)
    fs = 4e6; tt = np.arange(int(t[-1] * fs)) / fs; j = np.clip(np.searchsorted(t, tt, 'right') - 1, 0, len(x) - 1)
    ok = (tt - t[j]) < 12e-6; tt = tt[ok]; y = x[j][ok]; y = y - y.mean()
    best = (0, 0, None)
    for f in np.arange(15728, 15741, 0.1):
        ph = ((tt * f) % 1.0 * 64).astype(int)
        cnt = np.bincount(ph, minlength=64); s = np.bincount(ph, y, 64); m = s / np.maximum(cnt, 1)
        z = m.std() / (y.std() / np.sqrt(cnt.mean() / (fs / 2e5)))   # ~independent samples every 5 us
        if z > best[0]: best = (z, f, m)
    m = best[2]; depth = m.max() - m.min()
    print(f'{fn.split("/")[-1]:18s} line {best[1]:8.1f} Hz  fold z {best[0]:6.1f}  profile p-p {depth:5.2f} (gain units)')
