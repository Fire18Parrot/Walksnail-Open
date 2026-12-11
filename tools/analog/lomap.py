#!/usr/bin/env python3
"""Map de-interleave buffer columns to carrier frequencies from a fine LO sweep.

Input: DIR/<MHz>.bin files from memsnap (147456-byte decode-buffer snapshots), LO stepped across an analog VTX,
plus empty-channel captures (MHz < 5800). For each LO f and column j (of 36 x 1536 cells) the mean of a cell
statistic over rows and decodes gives M[f, j]. A column at baseband offset nu_j sees the VTX spectrum feature
at f + nu_j, so columns are shifted copies of one curve: M[f, j] ~ S(f + nu_j). Iteratively align every column
to a common template to estimate nu_j (MHz).

Usage: lomap.py DIR [stat]   stat = c (3rd field, default) | p (|z|^2) | a (|z|)
Writes DIR/nu_<stat>.npy (nu per column) and DIR/lomap_<stat>.png.
"""
import glob
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dtintlv_cells as cells  # noqa: E402

D = sys.argv[1]
ST = sys.argv[2] if len(sys.argv) > 2 else "c"


def colstat(path):
    cs = cells.cells(path, L=147456, nbytes=147456)
    seen, acc = set(), []
    for I, Q, C in cs:
        h = hash(I.tobytes())
        if h in seen:
            continue
        seen.add(h)
        z2 = I.astype(float) ** 2 + Q.astype(float) ** 2
        v = {"c": C.astype(float), "p": z2, "a": np.sqrt(z2)}[ST]
        acc.append(v.reshape(36, 1536).mean(0))
    return np.mean(acc, 0), len(acc)


files = sorted(glob.glob(D + "/*.bin"), key=lambda p: float(os.path.basename(p)[:-4]))
fs, rows, empty = [], [], []
for p in files:
    f = float(os.path.basename(p)[:-4])
    v, n = colstat(p)
    if n == 0:
        print("no decodes", f)
        continue
    (empty if f < 5800 else rows).append(v)
    if f >= 5800:
        fs.append(f)
fs = np.array(fs)
M = np.array(rows) - np.mean(empty, 0)          # [nf, 1536]
M = (M - M.mean(0)) / (M.std(0) + 1e-9)
print("LO steps", len(fs), "empty", len(empty))

# upsample along f to 0.05 MHz for sub-step shifts
fu = np.arange(fs[0], fs[-1] + 1e-9, 0.05)
Mu = np.array([np.interp(fu, fs, M[:, j]) for j in range(M.shape[1])])   # [1536, nfu]
step = 0.05
maxs = int(round(12 / step))                    # search +-12 MHz


def best_shift(x, t):
    best, bs = -9, 0
    for s in range(-maxs, maxs + 1):
        if s >= 0:
            a, b = x[s:], t[: len(t) - s]
        else:
            a, b = x[: len(x) + s], t[-s:]
        if len(a) < 60:
            continue
        r = np.corrcoef(a, b)[0, 1]
        if r > best:
            best, bs = r, s
    return bs, best


tmpl = Mu.mean(0)
nu = np.zeros(1536)
for it in range(3):
    sh = np.zeros(1536, int)
    q = np.zeros(1536)
    for j in range(1536):
        sh[j], q[j] = best_shift(Mu[j], tmpl)
    nu = sh * step
    al = []
    for j in range(1536):
        al.append(np.roll(Mu[j], -sh[j]))
    tmpl = np.mean([a for a, qq in zip(al, q) if qq > np.median(q)], 0)
    print("iter", it, "median corr %.2f" % np.median(q), "nu range %.2f..%.2f" % (nu.min(), nu.max()))
np.save(D + "/nu_%s.npy" % ST, nu)
np.save(D + "/q_%s.npy" % ST, q)

import matplotlib  # noqa: E402
matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
fig, ax = plt.subplots(3, 1, figsize=(16, 11))
ax[0].imshow(M.T, aspect="auto", extent=[fs[0], fs[-1], 1536, 0], cmap="RdBu_r", vmin=-2.5, vmax=2.5)
ax[0].set_title("column response vs LO (stat %s)" % ST)
ax[1].scatter(np.arange(1536), nu, s=2, c=q, cmap="viridis")
ax[1].set_title("estimated offset nu (MHz) per column, colour = match quality")
order = np.argsort(nu)
ax[2].imshow(M[:, order].T, aspect="auto", extent=[fs[0], fs[-1], 1536, 0], cmap="RdBu_r", vmin=-2.5, vmax=2.5)
ax[2].set_title("columns sorted by nu")
plt.tight_layout()
plt.savefig(D + "/lomap_%s.png" % ST, dpi=70)
