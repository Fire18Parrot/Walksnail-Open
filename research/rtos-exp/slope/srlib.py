# srlib.py: decode a raw gain capture (lg/*.bin, 3 words per read: 0x408 0x40c 0x410 + u64 ns stamp per 256)
# into gain-update events placed on the video raster, the same way avlive does on the goggles.
import numpy as np

ALPHA = 0.55
LINES = 525


def load(path):
    raw = open(path, 'rb').read(); n = (len(raw) // (12 * 256 + 8)) * 256
    a = np.frombuffer(raw[:12 * n], '<u4').reshape(n, 3).astype(np.int64)
    ts = np.frombuffer(raw[12 * n:12 * n + 8 * (n // 256)], '<u8').astype(float)
    t = np.interp(np.arange(n), np.arange(0, n, 256), ts) / 1e9; t -= t[0]
    x = (((a[:, 0] >> 24) & 0x3f) + ((a[:, 1] >> 24) & 0x3f) + ((a[:, 1] >> 8) & 0x3f) + ((a[:, 2] >> 8) & 0x3f)).astype(float)
    return t, x


def events(t, x, grp=1.5e-6, hold=12e-6):
    """one event per gain update: (time of first chain change, settled sum, loop-inverted value u)."""
    ch = np.flatnonzero(np.diff(x)) + 1
    tc = t[ch]
    start = np.r_[True, np.diff(tc) > grp]          # a new update begins after a quiet gap
    si = np.flatnonzero(start)
    te = tc[si]
    end_idx = np.r_[si[1:], len(ch)] - 1             # last change of the group
    g = x[ch[end_idx]]
    u = g.copy()
    close = np.r_[False, np.diff(te) < hold]
    u[1:] = np.where(close[1:], g[:-1] + (g[1:] - g[:-1]) / ALPHA, g[1:])
    return te, g, u, close


def line_rate(t, x):
    def score(fl):
        m = t < 0.4; ph = (t[m] * fl) % 1; bi = (ph * 96).astype(int)
        p = np.bincount(bi, x[m], 96) / np.maximum(np.bincount(bi, minlength=96), 1); return p.var()
    fl = max(np.arange(15728, 15742, 0.05), key=score); fl = max(np.arange(fl - 0.06, fl + 0.06, 0.002), key=score)

    def fscore(fl):
        line = t * fl; li = np.floor(line).astype(np.int64); col = np.minimum(((line - li) * 48).astype(int), 47); row = li % LINES
        k = row * 48 + col; gg = np.bincount(k, x, LINES * 48) / np.maximum(np.bincount(k, minlength=LINES * 48), 1); return gg.var()
    return max(np.arange(fl - 0.01, fl + 0.01, 0.0005), key=fscore)


def raster(path):
    """events on the raster: frame index, row (0..524), x (0..1 along the line), value u (sign-normalised)."""
    t, x = load(path)
    fl = line_rate(t, x)
    te, g, u, close = events(t, x)
    L = te * fl
    # horizontal origin: put the blanking (largest column deviation of the fold) at x = 0.05
    W = 192; li = np.floor(L).astype(np.int64); col = np.minimum(((L - li) * W).astype(int), W - 1)
    cm = np.bincount(col, g, W) / np.maximum(np.bincount(col, minlength=W), 1)
    hb = np.argmax(np.abs(cm - np.median(cm))) / W
    L = L - hb + 0.05
    li = np.floor(L).astype(np.int64)
    # vertical origin: vblank = 20 rows whose mean is closest to the blanking level; start frames after it
    rows = li % LINES; xs = L - li
    act = (xs > 0.2) & (xs < 0.95)
    rm = np.bincount(rows[act], u[act], LINES) / np.maximum(np.bincount(rows[act], minlength=LINES), 1)
    bl = np.bincount(rows[xs < 0.1], u[xs < 0.1], LINES) / np.maximum(np.bincount(rows[xs < 0.1], minlength=LINES), 1)
    k20 = np.ones(20) / 20
    d = np.abs(np.convolve(np.r_[rm, rm[:19]], k20, 'valid') - np.convolve(np.r_[bl, bl[:19]], k20, 'valid'))
    vb = int(np.argmin(d[:263]))
    L = L - (vb + 20)
    li = np.floor(L).astype(np.int64)
    fr = li // LINES; row = li - fr * LINES; xs = L - li
    # sign: picture content should be brighter than the sync/blanking level
    s = 1.0 if np.median(u[(xs > 0.2) & (row < 480)]) > np.median(u[xs < 0.08]) else -1.0
    u = s * u; mu, sd = u.mean(), u.std(); u = (u - mu) / sd
    keep = fr >= 0
    return dict(fr=fr[keep], row=row[keep], x=xs[keep], u=u[keep], close=close[keep], fl=fl, nfr=int(fr.max()))
