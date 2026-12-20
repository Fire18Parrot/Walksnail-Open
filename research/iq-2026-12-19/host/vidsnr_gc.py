#!/usr/bin/env python3
"""vidsnr_gc.py FILES -- video strength in wo-gcap captures. High-pass 3-150 kHz; video power = covariance
with the same signal one NTSC line later (neighbouring lines alike), noise = variance - that. Prints mean gain,
video rms, noise rms, SNR (dB)."""
import sys, numpy as np
L = 1 / 15734.264
for fn in sys.argv[1:]:
    d = np.fromfile(fn, np.uint32); ps = float(d[0]); ev = d[1:].reshape(-1, 2)
    if len(ev) < 1000: print(fn, 'too few events'); continue
    t = ev[:, 0] * ps * 1e-12; x = ev[:, 1].astype(float); fs = 1e6; tt = np.arange(int(t[-1] * fs)) / fs
    j = np.clip(np.searchsorted(t, tt, 'right') - 1, 0, len(x) - 1); y = x[j] - x[j].mean(); n = len(y)
    Y = np.fft.rfft(y); f = np.fft.rfftfreq(n, 1 / fs); Y[f < 3000] = 0; Y[f > 150e3] = 0; y = np.fft.irfft(Y, n)
    gap = (tt - t[j]) > 12e-6; k = int(round(L * fs)); m = ~gap[:-k] & ~gap[k:]
    a, b = y[:-k][m], y[k:][m]; v = np.mean(a * b); tot = 0.5 * (np.mean(a * a) + np.mean(b * b))
    vr = np.sqrt(max(v, 1e-9)); nr = np.sqrt(max(tot - v, 1e-9))
    print(f'{fn.split("/")[-1]:14s} gain {x.mean():6.1f}  ev/s {len(t)/t[-1]/1e3:5.0f}k  video {vr:5.2f}  noise {nr:5.2f}  SNR {20*np.log10(vr/nr):+6.1f} dB')
