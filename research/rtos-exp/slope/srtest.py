# srtest.py CAPTURE [VX VY]: compare the live reconstruction (avlive-style) with motion-compensated multi-field
# super-resolution on a saved raw capture. Synthetic camera motion (VX fine columns / VY rows per field) is added to
# the event positions; the reference is the static leave-window-out stack of the same capture, moved the same way.
import sys, numpy as np
from PIL import Image
import srlib

W, RH = 192, 240                       # fine grid; field rows used (active picture)
import os; ORACLE = os.environ.get('ORACLE') == '1'; K = int(os.environ.get('K', 6))
path = sys.argv[1]; VX = float(sys.argv[2]) if len(sys.argv) > 2 else 0.0; VY = float(sys.argv[3]) if len(sys.argv) > 3 else 0.0
out = sys.argv[4] if len(sys.argv) > 4 else None
R = srlib.raster(path)
fld = (R['row'] >= 262).astype(int); r = np.where(fld, R['row'] - 262, R['row'])
n = R['fr'] * 2 + fld                  # field index (60 Hz)
m = r < RH
n, r, x, u = n[m], r[m], R['x'][m], R['u'][m]
NF = int(n.max()) + 1

# synthetic motion (content moves by +VX columns, +VY rows per field); static-scene coordinates are (x, r)
xm = (x + VX * n / W) % 1
rm = (r + VY * n) % RH


def splat(sel, xs, rs, vals, rad, wts=None):
    """normalised triangular splat onto RH x W (rows: nearest + linear vertical weight if fractional)."""
    S = np.zeros((RH, W)); C = np.zeros((RH, W))
    wv = np.ones(sel.sum()) if wts is None else wts
    xs, rs, vals = xs[sel], rs[sel], vals[sel]
    r0 = np.floor(rs).astype(int); fr_ = rs - r0
    for dr, ww in ((0, 1 - fr_), (1, fr_)):
        rr = r0 + dr; ok = (rr >= 0) & (rr < RH) & (ww > 0)
        c0 = xs * W - 0.5
        for dc in range(-int(np.ceil(rad)), int(np.ceil(rad)) + 1):
            cc = np.round(c0).astype(int) + dc
            kw = np.maximum(0, 1 - np.abs(cc - c0) / rad) * ww * wv
            ok2 = ok & (cc >= 0) & (cc < W) & (kw > 0)
            np.add.at(S, (rr[ok2], cc[ok2]), (kw * vals)[ok2]); np.add.at(C, (rr[ok2], cc[ok2]), kw[ok2])
    return S, C


# static reference: all fields, unmoved, fine kernel
S_all, C_all = splat(np.ones(len(u), bool), x, r.astype(float), u, 1.5)


REFIMG = None
if os.environ.get('REF'):
    _R = srlib.raster(os.environ['REF']); _f = (_R['row'] >= 262).astype(int); _r = np.where(_f, _R['row'] - 262, _R['row']); _m = _r < RH
    _S, _C = splat(_m, _R['x'], _r.astype(float), _R['u'], 3); REFIMG = _S / np.maximum(_C, 1e-6)


def reference(f, K):
    if REFIMG is not None: return bshift(REFIMG, VY * f, VX * f)
    w = (n > f - K) & (n <= f)
    Sw, Cw = splat(w, x, r.astype(float), u, 1.5)
    ref = (S_all - Sw) / np.maximum(C_all - Cw, 1e-6)
    # move it the way the content moved at field f
    return bshift(ref, VY * f, VX * f)


def bshift(a, dy, dx):
    yy, xx = np.mgrid[0:RH, 0:W].astype(float); yy -= dy; xx -= dx
    y0 = np.floor(yy).astype(int); x0 = np.floor(xx).astype(int); fy = yy - y0; fx = xx - x0
    Y0, Y1, X0, X1 = y0 % RH, (y0 + 1) % RH, x0 % W, (x0 + 1) % W
    return (a[Y0, X0] * (1 - fy) * (1 - fx) + a[Y1, X0] * fy * (1 - fx) + a[Y0, X1] * (1 - fy) * fx + a[Y1, X1] * fy * fx)


def live_field(f):
    """avlive-style: this field's updates, linearly interpolated along each line (48 cells), shown bilinearly."""
    sel = n == f
    img = np.full((RH, W), np.nan)
    rr = np.round(rm[sel]).astype(int); xx = xm[sel]; vv = u[sel]
    gx = (np.arange(48) + 0.5) / 48
    for row in np.unique(rr):
        if row < 0 or row >= RH: continue
        k = rr == row
        if k.sum() < 2: continue
        o = np.argsort(xx[k]); c48 = np.interp(gx, xx[k][o], vv[k][o])
        img[row] = np.interp((np.arange(W) + 0.5) / W, gx, c48)
    return img


def fill(img, prev):
    bad = np.isnan(img)
    if prev is not None: img[bad] = prev[bad]
    return np.nan_to_num(img)


HANN = np.outer(np.hanning(RH), np.hanning(W))


def prep(a):
    k = np.array([1, 4, 6, 4, 1.0]) / 16
    b = np.apply_along_axis(lambda c: np.convolve(np.r_[c[:2][::-1], c, c[-2:][::-1]], k, 'valid'), 0, a)
    b = b[:, :]; b[:, :24] = b[:, 24:25]
    return (b - b.mean()) * HANN


def phasecorr(a, b, lim=(24, 32)):
    A = np.fft.fft2(prep(a)); B = np.fft.fft2(prep(b))
    P = A * np.conj(B); P /= np.abs(P) + 1e-9
    c = np.real(np.fft.ifft2(P))
    yy = np.fft.fftfreq(RH) * RH; xx = np.fft.fftfreq(W) * W
    c = np.where((np.abs(yy)[:, None] <= lim[0]) & (np.abs(xx)[None, :] <= lim[1]), c, -1e9)
    i = np.unravel_index(np.argmax(c), c.shape)
    d = [i[0], i[1]]
    for ax, N in ((0, RH), (1, W)):     # parabolic sub-pixel
        cm = c[(i[0] - (ax == 0)) % RH, (i[1] - (ax == 1)) % W]; cp = c[(i[0] + (ax == 0)) % RH, (i[1] + (ax == 1)) % W]
        den = cm - 2 * c[i] + cp; d[ax] += 0.5 * (cm - cp) / den if den != 0 else 0
        if d[ax] > N / 2: d[ax] -= N
    return d                            # shift that maps b onto a


STEP = {}


def step(g):
    """motion of field g relative to field g-1 (from the noise-reduced pictures, same-parity pair halved)"""
    if g not in STEP:
        if ORACLE: STEP[g] = (VY, VX)
        else:
            dy, dx = phasecorr(tnr[g], tnr[g - 2]) if g >= 2 else (0.0, 0.0)
            STEP[g] = (dy / 2, dx / 2)
    return STEP[g]


def sr_field(f, K, lives, rad=float(os.environ.get('RAD', 4)), sigma=float(os.environ.get('SIG', 1.2))):
    """motion-compensated stack of fields f-K+1..f onto the fine grid, robust to local motion."""
    cur = lives[f]
    S = np.zeros((RH, W)); C = np.zeros((RH, W)); est = []
    for k in range(K):
        g = f - k
        if g < 0: break
        dy = dx = 0.0
        for h in range(g + 1, f + 1): sy, sx = step(h); dy += sy; dx += sx
        est.append((dy, dx))
        sel = n == g
        xs = (xm[sel] + dx / W) % 1; rs = (rm[sel] + dy) % RH
        # robust weight: past samples that disagree with the current field's own estimate are moving content
        if k:
            ri = np.clip(np.round(rs).astype(int), 0, RH - 1); ci = np.clip((xs * W).astype(int), 0, W - 1)
            wts = (np.exp(-((u[sel] - cur[ri, ci]) ** 2) / (2 * sigma ** 2)) if sigma > 0 else 1.0) * (float(os.environ.get('DEC', 0.85)) ** k) * np.ones(sel.sum())
        else:
            wts = np.ones(sel.sum())
        allm = np.ones(sel.sum(), bool)
        s_, c_ = splat(allm, xs, rs, u[sel], rad, wts); S += s_; C += c_
    img = np.where(C > 0.05, S / np.maximum(C, 1e-9), np.nan)
    return img, est


def score(img, ref):
    c0 = int(os.environ.get("SC0", 0)); a = img[:, c0:].ravel(); b = ref[:, c0:].ravel()    # active picture (skip the blanking columns)
    ok = np.isfinite(a)
    A = np.vstack([a[ok], np.ones(ok.sum())]).T; coef, *_ = np.linalg.lstsq(A, b[ok], rcond=None)
    e = b[ok] - A @ coef
    return np.sqrt(np.mean(e ** 2)) / b[ok].std()           # relative RMS error after gain/offset fit


lives = []; prev = None
for f in range(NF):
    lv = fill(live_field(f), prev); lives.append(lv); prev = lv
# avlive-like temporal noise reduction on the live fields (noise-adaptive blend)
tnr = []; acc = None
for f in range(NF):
    if acc is None: acc = lives[f].copy()
    else:
        d = lives[f] - acc; ad = np.abs(d); thr = 0.9
        w = np.where(ad >= thr, 1.0, (24 + ad * ad * 232 / thr ** 2) / 256)
        acc = acc + d * w
    tnr.append(acc.copy())

res = {'live': [], 'tnr': [], 'sr': []}; mest = []
for f in range(K + 4, NF - 2, 3):
    ref = reference(f, K)
    s, est = sr_field(f, K, lives); s = fill(s, lives[f])
    res['live'].append(score(lives[f], ref)); res['tnr'].append(score(tnr[f], ref)); res['sr'].append(score(s, ref))
    if len(est) > 1: mest.append(est[1])
print('%s VX %.1f VY %.1f  fields %d' % (path.split('/')[-1], VX, VY, NF))
for k, v in res.items(): print('  %-5s rel.err %.3f' % (k, np.mean(v)))
if mest: me = np.array(mest); print('  motion est (1 field back): dy %.2f±%.2f dx %.2f±%.2f (true %.1f %.1f)' % (me[:, 0].mean(), me[:, 0].std(), me[:, 1].mean(), me[:, 1].std(), VY, VX))

if out:
    f = NF // 2; ref = reference(f, K); s, _ = sr_field(f, K, lives); s = fill(s, lives[f])
    tiles = []
    for im in (lives[f], tnr[f], s, ref):
        v = im[:, 24:]; lo, hi = np.percentile(ref[:, 24:], 1), np.percentile(ref[:, 24:], 99)
        tiles.append(np.clip((v - lo) / (hi - lo), 0, 1))
    big = np.hstack([np.pad(t_, ((0, 0), (0, 4)), constant_values=1) for t_ in tiles])
    Image.fromarray((big * 255).astype(np.uint8)).resize((big.shape[1] * 2, RH * 2), Image.BICUBIC).save(out)
    print('  wrote', out, '(live | tnr | sr | reference)')
