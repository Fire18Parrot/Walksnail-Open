#!/usr/bin/env python3
"""still_recon.py OUT.png EV.bin...: one high-resolution greyscale frame of a still scene from many AVLIVE_DUMP
captures (no motion allowed: every sample of every capture is assumed to show the same picture).

Each gain update is the mean of the picture over one AGC window (~5.07 us) on one line. The windows start at
effectively random horizontal positions, so over a few minutes every row collects thousands of windows at
every offset. Per capture: loop correction (avlive's u = g_prev + (g - g_prev) / 0.55), windows without a gain
change inserted as repeats, line timing refined every CHUNK s by aligning the line-folded profile to a
reference, each field line levelled to its blanking. Then per frame row the window-start bins are deconvolved
(regularised least squares, boxcar forward model) on the GPU.  Env: BINS (fine bins per line, 1024),
COLS (output columns over the active line, 640), LAM (smoothness weight, 3.0), CHUNK (0.02 s)."""
import os, sys, struct, numpy as np, torch
from PIL import Image
out, files = sys.argv[1], sys.argv[2:]
TICK, WIN_US = 250e6, 5.07
BINS = int(os.environ.get('BINS', 1024)); LAM = float(os.environ.get('LAM', 3.0)); CHUNK = float(os.environ.get('CHUNK', 0.02))
dev = 'cuda' if torch.cuda.is_available() else 'cpu'
H = 480
S = np.zeros((H, BINS)); N = np.zeros((H, BINS)); ref = None
SP = np.zeros((2, H, BINS)); NP = np.zeros((2, H, BINS))


def load(fn):
    b = open(fn, 'rb').read()
    if len(b) < 44 or b[:4] != b'AVEV': return None
    n = struct.unpack_from('<I', b, 4)[0]; fl, = struct.unpack_from('<d', b, 8); t0, = struct.unpack_from('<Q', b, 16)
    h0, = struct.unpack_from('<d', b, 24); vs, = struct.unpack_from('<i', b, 32); sg, = struct.unpack_from('<d', b, 36)
    n = min(n, (len(b) - 44) // 9)
    ev = np.frombuffer(b[44:44 + n * 9], dtype=np.dtype([('t', '<u8'), ('x', 'u1')]))
    return ev, fl, t0, h0, vs, sg


for fn in files:
    r = load(fn)
    if r is None: print('skip', fn); continue
    ev, fl, t0, h0, vs, sg = r
    tt = ev['t'].astype(np.float64) - float(t0); xv = ev['x'].astype(np.float64)
    gap = np.diff(tt) > 1.5e-6 * TICK
    si = np.concatenate([[0], np.nonzero(gap)[0] + 1]); ei = np.concatenate([si[1:] - 1, [len(tt) - 1]])
    ts = tt[si]; g = xv[ei]
    d = np.diff(ts, prepend=ts[0] - 1e9) / TICK * 1e6
    u = g.copy(); c = d < 8
    u[1:][c[1:]] = g[:-1][c[1:]] + (g[1:][c[1:]] - g[:-1][c[1:]]) / 0.55
    u *= sg
    # repeats for windows with no change
    P = WIN_US * 1e-6 * TICK; dd = np.diff(ts); m_ = np.round(dd / P).astype(int) - 1
    ok = (dd > 1.5 * P) & (dd < 30e-6 * TICK)
    rep = np.where(ok & (os.environ.get("NOINS") is None), m_, 0); idx = np.repeat(np.arange(len(dd)), rep)
    j = np.concatenate([np.arange(1, k + 1) for k in rep[rep > 0]]) if rep.sum() else np.zeros(0)
    ins_t = ts[idx] + j * dd[idx] / (rep[idx] + 1); ins_u = u[idx]
    ts = np.concatenate([ts, ins_t]); u = np.concatenate([u, ins_u]); o = np.argsort(ts); ts, u = ts[o], u[o]
    # window start, in lines; the update marks the window end
    L = ts / TICK * fl - h0 - WIN_US * 1e-6 * fl
    # refine line phase per chunk
    sec = ts / TICK; ch = np.floor((sec - sec[0]) / CHUNK).astype(int)
    shift = np.zeros(ch.max() + 1)
    nb = 256
    profs = []
    for k in range(ch.max() + 1):
        mk = ch == k
        if mk.sum() < 500: profs.append(None); continue
        ph = (L[mk] % 1) * nb; bi = ph.astype(int) % nb
        cnt = np.bincount(bi, minlength=nb); s = np.bincount(bi, u[mk], nb)
        p = s / np.maximum(cnt, 1); p -= p.mean(); profs.append(p)
    if ref is None:
        ref = np.nanmean([p for p in profs if p is not None], axis=0)
    F = np.fft.rfft(ref)
    for k, p in enumerate(profs):
        if p is None: continue
        xc = np.fft.irfft(np.fft.rfft(p) * np.conj(F), nb)
        i = int(np.argmax(xc)); y0, y1, y2 = xc[i - 1], xc[i], xc[(i + 1) % nb]
        den = y0 - 2 * y1 + y2; sub = 0.5 * (y0 - y2) / den if den != 0 else 0
        sh = (i + sub) / nb; shift[k] = sh - 1 if sh > 0.5 else sh
    # smooth the shifts (line timing is crystal-stable; the estimate is noisy)
    ks = np.arange(len(shift)); good = np.array([p is not None for p in profs])
    sm = np.convolve(np.pad(np.unwrap(shift[good] * 2 * np.pi) / (2 * np.pi), 5, mode='edge'), np.ones(11) / 11, 'valid')
    shift_s = np.interp(ks, ks[good], sm)
    L = L - shift_s[ch]
    print('%s: %d samples, line-phase correction %.3f..%.3f line' % (os.path.basename(fn), len(L), shift_s.min(), shift_s.max()))
    # frame row
    li = np.floor(L).astype(np.int64); x = L - li
    a = li - vs - 10; fr = np.floor_divide(a, 525); rr = a - fr * 525
    fld = (rr >= 262).astype(int); row = np.where(fld == 1, rr - 262, rr)
    keep = row < 240
    # level each field line to its blanking: blanking samples x in 0.03..0.10, per (frame, field, row), smoothed
    key = (fr * 2 + fld) * 240 + row
    bl = keep & (x > 0.03) & (x < 0.10)
    uk, inv = np.unique(key[keep], return_inverse=True)
    sb = np.bincount(np.searchsorted(uk, key[bl]), u[bl], len(uk)); nbk = np.bincount(np.searchsorted(uk, key[bl]), minlength=len(uk))
    lev = np.where(nbk > 0, sb / np.maximum(nbk, 1), np.nan)
    # smooth over +-4 rows of the same field (keys are consecutive within a field)
    okl = ~np.isnan(lev); levi = np.interp(np.arange(len(lev)), np.nonzero(okl)[0], lev[okl])
    levs = np.convolve(np.pad(levi, 4, mode='edge'), np.ones(9) / 9, 'valid')
    uu = u[keep] - levs[inv]
    R = 2 * row[keep] + fld[keep]; B = (x[keep] * BINS).astype(int) % BINS
    # timing artifact: a 31-per-line ripple (and harmonics), same in sync/blanking as in the picture; fit per capture
    xk = x[keep]; cols = [np.ones_like(xk)]
    for h in (1, 2, 3):
        cols += [np.cos(2 * np.pi * 31 * h * xk), np.sin(2 * np.pi * 31 * h * xk)]
    Xm = np.vstack(cols).T; cf, *_ = np.linalg.lstsq(Xm, uu, rcond=None)
    if not os.environ.get('NORIP'): uu = uu - Xm[:, 1:] @ cf[1:]
    print('   ripple amplitude 31/62/93: %.2f %.2f %.2f' % tuple(np.hypot(cf[1::2], cf[2::2])))
    np.add.at(S, (R, B), uu); np.add.at(N, (R, B), 1)
    par = (li[keep] & 1).astype(int)                      # NTSC subcarrier sign flips every absolute line
    for q in (0, 1):
        mq = par == q; np.add.at(SP[q], (R[mq], B[mq]), uu[mq]); np.add.at(NP[q], (R[mq], B[mq]), 1)

np.savez(out.replace('.png', '_par.npz'), SP=SP, NP=NP)
print('samples per row per bin: median %.1f' % np.median(N))
# deconvolve: y_b = mean of I over [b, b + W) (circular per line), weighted LS + LAM * |D I|^2
W = int(round(WIN_US * 1e-6 * 15734.264 * BINS))
St = torch.tensor(S, dtype=torch.float64, device=dev); Nt = torch.tensor(N, dtype=torch.float64, device=dev)
Y = St / Nt.clamp(min=1)
k = torch.zeros(BINS, dtype=torch.float64, device=dev); k[:W] = 1.0 / W
Kf = torch.fft.rfft(k)
def A(I): return torch.fft.irfft(torch.fft.rfft(I, dim=1) * Kf, BINS, dim=1)          # (b) = mean I[b .. b+W)
def At(Z): return torch.fft.irfft(torch.fft.rfft(Z, dim=1) * Kf.conj(), BINS, dim=1)
def D(I): return torch.roll(I, -1, 1) - I
def Dt(Z): return torch.roll(Z, 1, 1) - Z
def Dv(I): return I[1:] - I[:-1]
def Dvt(Z): o = torch.zeros(H, BINS, dtype=Z.dtype, device=dev); o[1:] += Z; o[:-1] -= Z; return o
Wt = Nt
LV = float(os.environ.get('LAMV', 0.3))
def Nop(I): return At(Wt * A(I)) + LAM * Dt(D(I)) + LV * Dvt(Dv(I))
bvec = At(Wt * Y)
I = torch.zeros_like(bvec); r = bvec - Nop(I); p = r.clone(); rs = (r * r).sum()
for it in range(2000):
    Ap = Nop(p); al = rs / (p * Ap).sum(); I += al * p; r -= al * Ap; rn = (r * r).sum()
    if rn.sqrt() < 1e-6 * bvec.norm(): break
    p = r + rn / rs * p; rs = rn
print('cg iterations', it + 1)
img = I.cpu().numpy()
np.save(out.replace('.png', '.npy'), img); np.save(out.replace('.png', '_raw.npy'), (S / np.maximum(N, 1)))
X0 = 0.17; a0 = int(X0 * BINS)
act = img[:, a0:]
lo, hi = np.percentile(act, [0.5, 99.5]); im = np.clip((act - lo) / (hi - lo), 0, 1)
COLS = int(os.environ.get('COLS', 640))
Image.fromarray((im * 255).astype(np.uint8)).resize((COLS, H), Image.BILINEAR).save(out)
raw = (S / np.maximum(N, 1))[:, a0:]; lo, hi = np.percentile(raw, [0.5, 99.5])
Image.fromarray((np.clip((raw - lo) / (hi - lo), 0, 1) * 255).astype(np.uint8)).resize((COLS, H), Image.BILINEAR).save(out.replace('.png', '_raw.png'))
print('saved', out)
