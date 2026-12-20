#!/usr/bin/env python3
"""chansnr_cc.py FILES... -- per-chain and pair-sum line-tone SNR from wo ccap captures.
Power at NTSC line-rate harmonics (15734.26 Hz x 1..8) over the nearby median spectral floor,
from a 2 MHz sample-and-hold of each signal; also per-chain update rates."""
import sys, numpy as np
FL = 15734.264
def snr(t, x, fs=2e6):
    n = int(t[-1] * fs); tt = np.arange(n) / fs
    y = x[np.clip(np.searchsorted(t, tt, 'right') - 1, 0, len(x) - 1)].astype(float); y -= y.mean()
    S = np.abs(np.fft.rfft(y * np.hanning(n))) ** 2; df = fs / n; r = []
    for k in range(1, 9):
        i = int(round(k * FL / df)); r.append(10 * np.log10(S[i-2:i+3].max() / np.median(S[max(1, i-200):i+200])))
    return np.array(r)
for fn in sys.argv[1:]:
    d = np.fromfile(fn, np.uint32); psr = float(d[0]); ev = d[1:].reshape(-1, 2)
    t = ev[:, 0] * psr * 1e-12; t -= t[0]; w = ev[:, 1]
    ch = [((w >> (8*k)) & 0x3f).astype(int) for k in range(4)]
    sig = {'c0': ch[0], 'c1': ch[1], 'c2': ch[2], 'c3': ch[3], 'c0+c1': ch[0]+ch[1], 'c2+c3': ch[2]+ch[3], 'sum': sum(ch)}
    print(f'{fn.split("/")[-1]} {t[-1]*1e3:.0f} ms')
    for k, x in sig.items():
        upd = np.count_nonzero(np.diff(x)) / t[-1] / 1e3; s = snr(t, x)
        print(f'  {k:6s} mean {x.mean():5.1f} upd {upd:5.1f}k/s  SNR dB h1-8: ' + ' '.join(f'{v:5.1f}' for v in s) + f'  mean {s.mean():5.1f}')
