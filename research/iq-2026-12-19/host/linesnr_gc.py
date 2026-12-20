#!/usr/bin/env python3
"""linesnr_gc.py FILES... -- video signal strength in wo gcap captures: power at NTSC line-rate harmonics
(15734.26 Hz x 1..8) over the median spectral floor nearby, from a 2 MHz sample-and-hold of the gain sum."""
import sys, numpy as np
FL = 15734.264
for fn in sys.argv[1:]:
    d = np.fromfile(fn, np.uint32); psr = float(d[0]); ev = d[1:].reshape(-1, 2)
    t = ev[:, 0] * psr * 1e-12; x = ev[:, 1].astype(float)
    fs = 2e6; n = int(t[-1] * fs); tt = np.arange(n) / fs
    y = x[np.clip(np.searchsorted(t, tt, 'right') - 1, 0, len(x) - 1)]; y -= y.mean()
    S = np.abs(np.fft.rfft(y * np.hanning(n))) ** 2; f = np.fft.rfftfreq(n, 1 / fs); df = f[1]
    snr = []
    for k in range(1, 9):
        i = int(round(k * FL / df)); pk = S[i - 2:i + 3].max()
        fl = np.median(S[max(1, i - 200):i + 200]); snr.append(10 * np.log10(pk / fl))
    upd = len(x) / t[-1] / 1e3
    print(f'{fn.split("/")[-1]:18s} {t[-1]*1e3:6.0f} ms {upd:6.0f}k ev/s  line-harmonic SNR dB: ' + ' '.join(f'{s:5.1f}' for s in snr) + f'   mean {np.mean(snr):5.1f}')
