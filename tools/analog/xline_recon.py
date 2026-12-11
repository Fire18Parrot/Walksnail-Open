#!/usr/bin/env python3
"""xline_recon.py EV.bin OUT.png [FRAME_OFFSET] [COLS]: rebuild analog frames from an AVLIVE_DUMP capture.

The AGC updates are not locked to the video line, so each field's ~3000 gain updates fall at effectively random
horizontal positions. Two renders of the same frame, no temporal stacking:
  left : avlive-style, each line linearly interpolated from its own updates (48 cells)
  right: joint solve per field: every update = mean of the unknown image over its AGC window on its own row;
         minimise |A I - y|^2 + lh |Dh I|^2 + lv |Dv I|^2 (conjugate gradients on the GPU), COLS columns.
Updates are loop-corrected like avlive (u = g_prev + (g - g_prev) / 0.55), sign applied, and every row is
levelled to its blanking (smoothed over +-4 rows)."""
import sys, struct, numpy as np, torch
from PIL import Image
fn, out = sys.argv[1], sys.argv[2]; foff = int(sys.argv[3]) if len(sys.argv) > 3 else 0; COLS = int(sys.argv[4]) if len(sys.argv) > 4 else 96
dev = 'cuda' if torch.cuda.is_available() else 'cpu'
b = open(fn, 'rb').read()
n = struct.unpack_from('<I', b, 4)[0]; fl, = struct.unpack_from('<d', b, 8); t0, = struct.unpack_from('<Q', b, 16)
h0, = struct.unpack_from('<d', b, 24); vs, = struct.unpack_from('<i', b, 32); sg, = struct.unpack_from('<d', b, 36)
ev = np.frombuffer(b[44:44 + n * 9], dtype=np.dtype([('t', '<u8'), ('x', 'u1')]))
TICK = 250e6
tt = ev['t'].astype(np.float64) - float(ev['t'][0]); xv = ev['x'].astype(np.float64)
gap = np.diff(tt) > 1.5e-6 * TICK
si = np.concatenate([[0], np.nonzero(gap)[0] + 1])          # first event of each update
ei = np.concatenate([si[1:] - 1, [len(tt) - 1]])             # last event of each update -> final value
ts = tt[si]; g = xv[ei]
dtu = np.diff(ts, prepend=ts[0] - 1e9) / TICK * 1e6
u = g.copy(); close = dtu < 8
u[1:][close[1:]] = g[:-1][close[1:]] + (g[1:][close[1:]] - g[:-1][close[1:]]) / 0.55
u *= sg
# windows with no gain change leave no event but are real measurements (value unchanged): insert one sample
# per AGC period between consecutive updates (up to 30 us gaps; longer gaps are TX slots / dropouts)
P = 5.07e-6 * TICK; ins_t, ins_u = [], []
for k in range(len(ts) - 1):
    d = ts[k + 1] - ts[k]
    if 1.5 * P < d < 30e-6 * TICK:
        m_ = int(round(d / P)) - 1
        for j in range(1, m_ + 1): ins_t.append(ts[k] + j * d / (m_ + 1)); ins_u.append(u[k])
ts = np.concatenate([ts, ins_t]); u = np.concatenate([u, ins_u]); o_ = np.argsort(ts); ts, u = ts[o_], u[o_]
print('inserted %d unchanged-window samples' % len(ins_t))
L = (ts + float(ev['t'][0]) - float(t0)) / TICK * fl - h0
WIN = 5.07e-6 * fl                                           # AGC window in lines
Lc = L - WIN / 2                                             # the window ends at the update
a = np.floor(Lc).astype(np.int64) - vs - 10
fr = np.floor_divide(a, 525); r = a - fr * 525
fld = (r >= 262).astype(int); row = np.where(fld == 1, r - 262, r); x = Lc - np.floor(Lc)
H = 240; X0 = 0.17                                           # active picture starts after the blanking
frames = np.unique(fr); F = frames[len(frames) // 2 + foff]
imgs_old, imgs_new = [], []
for f in (0, 1):
    m = (fr == F) & (fld == f) & (row < H)
    R, Xs, Y = row[m], x[m], u[m]
    # level each row to its blanking (x in 0.03..0.12), smoothed over +-4 rows
    lev = np.full(H, np.nan)
    for k in range(H):
        q = Y[(R == k) & (Xs > 0.03) & (Xs < 0.12)]
        if len(q): lev[k] = np.median(q)
    ok = ~np.isnan(lev); lev = np.interp(np.arange(H), np.nonzero(ok)[0], lev[ok])
    lev = np.convolve(np.pad(lev, 4, mode='edge'), np.ones(9) / 9, 'valid')
    Y = Y - lev[R]
    act = Xs > X0 - WIN
    R, Xs, Y = R[act], Xs[act], Y[act]
    print('field %d: %d updates in the active picture (%.1f per line)' % (f, len(Y), len(Y) / H))
    # old: per-row linear interpolation at 48 cells over the active part
    oc = X0 + (np.arange(48) + 0.5) / 48 * (1 - X0)
    old = np.zeros((H, 48))
    for k in range(H):
        mk = R == k
        if mk.sum() >= 2: o = np.argsort(Xs[mk]); old[k] = np.interp(oc, Xs[mk][o], Y[mk][o])
    imgs_old.append(old)
    # new: joint least squares. Unknown grid H x COLS over x in [X0, 1). Sample = mean over [x0, x0 + WIN).
    cw = (1 - X0) / COLS
    rows_i, cols_i, vals = [], [], []
    for s in range(len(Y)):
        lo, hi = Xs[s], Xs[s] + WIN
        c0 = int(np.floor((lo - X0) / cw)); c1 = int(np.floor((hi - X0) / cw))
        cs = [c for c in range(c0, c1 + 1) if 0 <= c < COLS]
        if not cs: cs = [0 if lo < X0 else COLS - 1]
        wts = []
        for c in cs:
            a_, b_ = X0 + c * cw, X0 + (c + 1) * cw
            wts.append(max(min(hi, b_) - max(lo, a_), 1e-6))
        wts = np.array(wts) / sum(wts)
        for c, w in zip(cs, wts): rows_i.append(s); cols_i.append(R[s] * COLS + c); vals.append(w)
    A = torch.sparse_coo_tensor(torch.tensor(np.array([rows_i, cols_i])), torch.tensor(vals, dtype=torch.float32), (len(Y), H * COLS)).to(dev).coalesce()
    At = A.t().coalesce(); y = torch.tensor(Y, dtype=torch.float32, device=dev)
    lh, lv = float(sys.argv[5]) if len(sys.argv) > 5 else 0.3, float(sys.argv[6]) if len(sys.argv) > 6 else 1.0
    def Dh(v): v = v.view(H, COLS); return (v[:, 1:] - v[:, :-1])
    def Dv(v): v = v.view(H, COLS); return (v[1:] - v[:-1])
    def DhT(d): o = torch.zeros(H, COLS, device=dev); o[:, 1:] += d; o[:, :-1] -= d; return o.view(-1)
    def DvT(d): o = torch.zeros(H, COLS, device=dev); o[1:] += d; o[:-1] -= d; return o.view(-1)
    def N(v): return torch.sparse.mm(At, torch.sparse.mm(A, v[:, None]))[:, 0] + lh * DhT(Dh(v)) + lv * DvT(Dv(v))
    bvec = torch.sparse.mm(At, y[:, None])[:, 0]
    v = torch.zeros(H * COLS, device=dev); rr = bvec - N(v); p = rr.clone(); rs = rr @ rr
    for it in range(400):
        Ap = N(p); al = rs / (p @ Ap); v += al * p; rr -= al * Ap; rn = rr @ rr
        if rn.sqrt() < 1e-4 * bvec.norm(): break
        p = rr + rn / rs * p; rs = rn
    imgs_new.append(v.view(H, COLS).cpu().numpy())
def frame(fs, w):
    im = np.zeros((480, fs[0].shape[1])); im[0::2] = fs[0]; im[1::2] = fs[1]
    lo, hi = np.percentile(im, [1, 99]); im = np.clip((im - lo) / (hi - lo), 0, 1)
    return Image.fromarray((im * 255).astype(np.uint8)).resize((w, 480), Image.BILINEAR)
o, nw = frame(imgs_old, 640), frame(imgs_new, 640)
canvas = Image.new('L', (1290, 480), 0); canvas.paste(o, (0, 0)); canvas.paste(nw, (650, 0)); canvas.save(out)
print('saved', out)
