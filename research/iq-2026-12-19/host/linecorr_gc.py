#!/usr/bin/env python3
"""linecorr_gc.py FILES -- video evidence in wo-gcap captures: correlation of the gain stream with itself one
NTSC line later (63.556 us) minus at 1.5 lines. Neighbouring lines of a picture look alike, so >0 = video."""
import sys, numpy as np
L = 1 / 15734.264
for fn in sys.argv[1:]:
    d = np.fromfile(fn, np.uint32); ps = float(d[0]); ev = d[1:].reshape(-1, 2)
    t = ev[:, 0] * ps * 1e-12; x = ev[:, 1].astype(float)
    fs = 1e6; tt = np.arange(int(t[-1] * fs)) / fs; j = np.clip(np.searchsorted(t, tt, 'right') - 1, 0, len(x) - 1)
    ok = (tt - t[j]) < 12e-6; y = x[j] - x[j][ok].mean(); y[~ok] = np.nan
    def c(lag):
        k = int(round(lag * fs)); a, b = y[:-k], y[k:]; m = ~np.isnan(a) & ~np.isnan(b)
        return np.corrcoef(a[m], b[m])[0, 1]
    print(f'{fn.split("/")[-1]:18s} r(1 line) {c(L):+.3f}  r(1.5) {c(1.5*L):+.3f}  r(2) {c(2*L):+.3f}  diff {c(L)-c(1.5*L):+.3f}')
