#!/usr/bin/env python3
"""avana.py DUMP [--png out.png] — reconstruct a field from an AVLIVE_DUMP and score it.

Mirrors avlive's model: line L(t) = (t-t0)/TICK*fl - h0; u = g_prev + (g-g_prev)/alpha;
samples interpolated into 48 cells per line; fields 240 rows.
Scores: contrast (std of the picture), sharpness (mean |dx|), temporal noise (std over
time at the same cell), and events/s.
"""
import struct, sys
import numpy as np
from PIL import Image

TICK = 250e6
ALPHA = 0.55


def load(fn):
    b = open(fn, 'rb').read()
    if b[:4] != b'AVEV':
        raise SystemExit('not an AVEV dump')
    n, = struct.unpack_from('<I', b, 4)
    fl, = struct.unpack_from('<d', b, 8)
    t0, = struct.unpack_from('<Q', b, 16)
    h0, = struct.unpack_from('<d', b, 24)
    vs, = struct.unpack_from('<i', b, 32)
    sg, = struct.unpack_from('<d', b, 36)
    n = min(n, (len(b) - 44) // 9)
    ev = np.frombuffer(b[44:44 + n * 9], dtype=np.dtype([('t', '<u8'), ('x', 'u1')]))
    return ev, fl, t0, h0, vs, sg


def reconstruct(ev, fl, t0, h0, vs, sg, W=48, H=240, alpha=ALPHA):
    t = ev['t'].astype(np.float64)
    x = ev['x'].astype(np.float64)
    tc = (t - t0) / TICK
    L = tc * fl - h0
    # one sample per gain update: the chip changes all chains together
    dt = np.diff(tc)
    idx = np.concatenate([[0], np.nonzero(dt > 6e-6)[0] + 1])   # start of each update
    end = np.concatenate([idx[1:] - 1, [len(tc) - 1]])
    ts, g = tc[idx], x[end]
    keep = dt[idx[0]:] >= 0
    d = np.diff(ts)
    u = g.copy()
    c = np.concatenate([[False], d < 8e-6])
    u[1:][c[1:]] = g[:-1][c[1:]] + (g[1:][c[1:]] - g[:-1][c[1:]]) / alpha
    u = u * sg
    Ls = ts * fl - h0
    lines = np.floor(Ls).astype(np.int64)
    ph = Ls - lines
    a = lines - vs - 10
    fr = np.floor_divide(a, 525)
    r = a - fr * 525
    fld = (r >= 262).astype(np.int64)
    row = np.where(fld == 1, r - 262, r).astype(np.int64)
    ok = (row >= 0) & (row < H)
    # per (field, frame, row) interpolate to W cells
    key = (fld * 1000000 + (fr % 1000) * 1000 + row)
    order = np.argsort(key, kind='stable')
    key, ph, u, row, fld, fr = key[order], ph[order], u[order], row[order], fld[order], fr[order]
    out = {}
    bounds = np.nonzero(np.diff(key))[0] + 1
    starts = np.concatenate([[0], bounds])
    ends = np.concatenate([bounds, [len(key)]])
    cols = (np.arange(W) + 0.5) / W
    for s, e in zip(starts, ends):
        p = ph[s:e]
        v = u[s:e]
        if len(p) < 3:
            continue
        o = np.argsort(p, kind='stable')
        p, v = p[o], v[o]
        o2 = np.unique(p, return_index=True)[1]
        p, v = p[o2], v[o2]
        if len(p) < 3:
            continue
        out[(int(fld[s]), int(row[s]), int(fr[s]))] = np.interp(cols, p, v)
    return out


def score(out, W=48, H=240):
    # take the frames with the most rows
    from collections import defaultdict
    frames = defaultdict(dict)
    for (f, r, fr), v in out.items():
        frames[(fr, f)][r] = v
    best = max(frames.values(), key=len) if frames else {}
    if len(best) < 100:
        return None
    img = np.stack([best[r] for r in sorted(best)])
    # per-row blanking offset removal: subtract each row's mean over the first W/6 cells
    img = img - img[:, :W // 6].mean(axis=1, keepdims=True)
    contrast = float(img.std())
    sharp = float(np.abs(np.diff(img, axis=1)).mean())
    # temporal noise on the 2nd and 3rd most complete frames of the same field
    same = [fr for (fr, f), d in frames.items() if f == 0 and len(d) == len(best)]
    tn = float('nan')
    if len(same) >= 2:
        a = np.stack([frames[(same[0], 0)][r] for r in sorted(frames[(same[0], 0)])])
        b = np.stack([frames[(same[1], 0)][r] for r in sorted(frames[(same[1], 0)])])
        if a.shape == b.shape:
            tn = float((a - b).std())
    return img, contrast, sharp, tn


if __name__ == '__main__':
    fn = sys.argv[1]
    ev, fl, t0, h0, vs, sg = load(fn)
    span = (ev['t'][-1] - ev['t'][0]) / TICK
    out = reconstruct(ev, fl, t0, h0, vs, sg)
    r = score(out)
    if r is None:
        print('%s: too sparse' % fn)
        sys.exit()
    img, contrast, sharp, tn = r
    print('%s: %.2f s, %d ev/s, %d lines, contrast %.2f, sharp %.3f, temporal noise %.2f' %
          (fn, span, len(ev) / span, img.shape[0], contrast, sharp, tn))
    if '--png' in sys.argv:
        p = sys.argv[sys.argv.index('--png') + 1]
        im = np.clip((img - img.min()) / (np.ptp(img) + 1e-9) * 255, 0, 255).astype(np.uint8)
        Image.fromarray(im).resize((480, 576)).save(p)
        print('wrote', p)
