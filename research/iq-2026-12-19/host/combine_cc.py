#!/usr/bin/env python3
"""combine_cc.py FILES... -- offline test of chain-combining weights on wo ccap captures.
For each capture: line-harmonic SNR (h1-8 mean) of the plain 4-chain sum, each chip pair, and an
SNR-optimal weighted sum (w = R_noise^-1 * s from the per-chain spectra at the harmonics)."""
import sys, numpy as np
FL = 15734.264; FS = 2e6
def held(t, x, n):
    tt = np.arange(n) / FS; return x[np.clip(np.searchsorted(t, tt, 'right') - 1, 0, len(x) - 1)].astype(float)
def spec(y):
    y = y - y.mean(); return np.fft.rfft(y * np.hanning(len(y)))
def snr(Y, df):
    r = []
    for k in range(1, 9):
        i = int(round(k * FL / df)); P = np.abs(Y) ** 2
        r.append(10 * np.log10(P[i-2:i+3].max() / np.median(P[max(1, i-200):i+200])))
    return np.mean(r)
for fn in sys.argv[1:]:
    d = np.fromfile(fn, np.uint32); psr = float(d[0]); ev = d[1:].reshape(-1, 2)
    t = ev[:, 0] * psr * 1e-12; t -= t[0]; w = ev[:, 1]; n = int(t[-1] * FS); df = FS / n
    ch = [held(t, ((w >> (8*k)) & 0x3f), n) for k in range(4)]
    Y = np.array([spec(c) for c in ch])                      # 4 x F
    # signal vectors at harmonic peaks, noise covariance from nearby bins
    S = []; N = []
    for k in range(1, 9):
        i = int(round(k * FL / df)); j = i - 2 + np.argmax(np.abs(Y.sum(0)[i-2:i+3]))
        S.append(Y[:, j]); nb = np.r_[i-200:i-10, i+10:i+200]; N.append(Y[:, nb])
    S = np.array(S).T; N = np.concatenate(N, 1)
    R = (N @ N.conj().T).real / N.shape[1]; s = np.sqrt((np.abs(S) ** 2).mean(1)) * np.sign((S * S[0].conj()).real.mean(1))
    wo = np.linalg.solve(R + 1e-9 * np.eye(4), s); wo /= np.abs(wo).sum() / 4
    combos = {'sum': [1,1,1,1], 'c0+c1': [1,1,0,0], 'c2+c3': [0,0,1,1], 'no c2': [1,1,0,1], 'optimal': wo}
    out = []
    for k, wt in combos.items():
        out.append(f'{k} {snr(np.tensordot(np.array(wt, float), Y, 1), df):5.2f}')
    print(f'{fn.split("/")[-1]:14s}', '  '.join(out), '  w_opt', ' '.join(f'{x:+.2f}' for x in wo))
