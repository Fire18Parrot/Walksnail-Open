#!/usr/bin/env python3
"""Estimate the width of the decoder's spectrum slice for each br_bw value.

DIR/v<N>/<MHz>.bin: memsnap captures of 0x30170000 (147456 bytes) with the LO pinned at MHz (5500 = empty).
For each LO, the per-position mean |z| over the 192 frequency positions (8 blocks x 288 rows averaged),
minus the empty channel, gives a curve per position vs LO. Positions are consecutive carriers, so position p
sees the same feature as position 0 shifted by p * spacing. Fit that shift over positions 0..140.
Usage: brbw_span.py DIR
"""
import glob
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dtintlv_cells as cells  # noqa: E402


def load(path):
    seen, acc = set(), []
    for I, Q, C in cells.cells(path, L=147456, nbytes=147456):
        h = hash(I.tobytes())
        if h in seen:
            continue
        seen.add(h)
        acc.append(np.hypot(I.astype(float), Q.astype(float)))
    return acc


def lag(x, t, step, maxs):
    best = (-9.0, 0)
    for s in range(-maxs, maxs + 1):
        a, b = (x[s:], t[: len(t) - s]) if s >= 0 else (x[: len(x) + s], t[-s:])
        if len(a) < len(x) // 3:
            continue
        r = np.corrcoef(a, b)[0, 1]
        best = max(best, (r, s))
    return best[1] * step, best[0]


for d in sorted(glob.glob(sys.argv[1] + "/v*")):
    fs, P, emp, nd = [], [], None, []
    for p in sorted(glob.glob(d + "/*.bin"), key=lambda p: float(os.path.basename(p)[:-4])):
        f = float(os.path.basename(p)[:-4])
        acc = load(p)
        nd.append(len(acc))
        if not acc:
            continue
        a = np.mean(acc, 0)
        per = np.corrcoef(a.reshape(-1, 192)[0::8].ravel(), a.reshape(-1, 192)[1::8].ravel())[0, 1]
        prof = a.reshape(-1, 8, 192).mean((0, 1))
        if f < 5800:
            emp = prof
        else:
            fs.append(f)
            P.append(prof)
    tag = os.path.basename(d)
    if len(P) < 5 or emp is None:
        print(tag, "decodes per LO", nd, "-> too few to fit")
        continue
    fs = np.array(fs)
    M = np.array(P) - emp
    M = M - M.mean(1, keepdims=True)
    M = (M - M.mean(0)) / (M.std(0) + 1e-9)
    st = 0.05
    fu = np.arange(fs[0], fs[-1] + 1e-9, st)
    U = np.array([np.interp(fu, fs, M[:, k]) for k in range(192)])
    sh = np.array([lag(U[k], U[0], st, int(6 / st)) for k in range(0, 141, 4)])
    ks = np.arange(0, 141, 4)
    good = sh[:, 1] > 0.5
    if good.sum() < 5:
        print(tag, "decodes per LO", nd, "-> no consistent shift (median r %.2f)" % np.median(sh[:, 1]))
        continue
    slope = np.polyfit(ks[good], sh[good, 0], 1)[0]
    print(tag, "decodes/LO min %d; 192-block repeat corr %.2f; shift slope %.2f kHz/position -> 192 positions = %.2f MHz (%d/%d fits r>0.5)"
          % (min(nd), per, slope * 1e3, abs(slope) * 192, good.sum(), len(ks)))
