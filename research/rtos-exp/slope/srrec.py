# srrec.py CAPTURE VX VY [OUT.gif]: recursive motion-compensated keyframe stacking.
# Each new field is registered against the running keyframe (estimate = S/C), the keyframe accumulators are warped by
# that motion and decayed, then the field's samples are splatted in. Compared with live/tnr against REF (other capture).
import sys, os
sys.argv = [sys.argv[0]] + sys.argv[1:]
_src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'srtest.py')).read().split('res =')[0]
exec(_src)
LAM = float(os.environ.get('LAM', 0.97)); RADR = float(os.environ.get('RAD', 5))
OUTG = sys.argv[4] if len(sys.argv) > 4 else None


def field_img(g, rad):
    sel = n == g
    S, C = splat(np.ones(sel.sum(), bool), xm[sel], rm[sel], u[sel], rad)
    return S, C


def rowdemean(a, m):
    a = np.where(m, a, 0.0); k = np.maximum(m.sum(1, keepdims=True), 1)
    return np.where(m, a - a.sum(1, keepdims=True) / k, 0.0)


def register(Fs, Fc, E, Ec, pred, lim=(6, 12)):
    """shift (dy, dx) that moves the keyframe E onto the field: masked cross-correlation near the prediction"""
    mf = Fc > 0.3; me = Ec > 0.5
    if os.environ.get('ROWDM', '0') == '1': f = rowdemean(Fs / np.maximum(Fc, 1e-9), mf); e = rowdemean(E, me)
    else:
        f0 = Fs / np.maximum(Fc, 1e-9); f = np.where(mf, f0 - f0[mf].mean(), 0.0); e = np.where(me, E - E[me].mean(), 0.0)
    Fw = np.fft.fft2(f); Ew = np.fft.fft2(e)
    P = Fw * np.conj(Ew); P /= np.abs(P) ** float(os.environ.get('WH', 0.5)) + 1e-9
    c = np.real(np.fft.ifft2(P))
    # normalise by overlap of the masks
    ov = np.real(np.fft.ifft2(np.fft.fft2(mf.astype(float)) * np.conj(np.fft.fft2(me.astype(float)))))
    c = c / np.maximum(ov, 0.3 * ov.max())
    yy = np.fft.fftfreq(RH) * RH; xx = np.fft.fftfreq(W) * W
    dyw = (yy[:, None] - pred[0] + RH / 2) % RH - RH / 2; dxw = (xx[None, :] - pred[1] + W / 2) % W - W / 2
    c = np.where((np.abs(dyw) <= lim[0]) & (np.abs(dxw) <= lim[1]), c, -1e18)
    i = np.unravel_index(np.argmax(c), c.shape); d = [float(yy[i[0]]), float(xx[i[1]])]
    for ax in (0, 1):
        im = list(i); ip = list(i); im[ax] = (i[ax] - 1) % c.shape[ax]; ip[ax] = (i[ax] + 1) % c.shape[ax]
        cm, cp = c[tuple(im)], c[tuple(ip)]
        if cm > -1e17 and cp > -1e17:
            den = cm - 2 * c[i] + cp
            if den < 0: d[ax] += 0.5 * (cm - cp) / den
    return d


S = np.zeros((RH, W)); C = np.zeros((RH, W)); vel = [0.0, 0.0]; outs = []; ests = []
for g in range(NF):
    Fs, Fc = field_img(g, RADR)
    NREG = int(os.environ.get('NREG', 1)); Rs, Rc = Fs.copy(), Fc.copy()
    for h in range(1, NREG):
        if g - h < 0: break
        a, b = field_img(g - h, RADR); Rs += bshift(a, vel[0] * h, vel[1] * h); Rc += bshift(b, vel[0] * h, vel[1] * h)
    if g >= 2 and C.max() > 0:
        E = S / np.maximum(C, 1e-9)
        d = (VY, VX) if ORACLE else register(Rs, Rc, E, C, vel)
        vel = [0.7 * vel[0] + 0.3 * d[0], 0.7 * vel[1] + 0.3 * d[1]]
        S = bshift(S, d[0], d[1]); C = bshift(C, d[0], d[1]); ests.append(d)
    S = S * LAM + Fs; C = C * LAM + Fc
    est = np.where(C > 0.2, S / np.maximum(C, 1e-9), np.nan)
    outs.append(fill(est, lives[g]))

res = {'live': [], 'tnr': [], 'rec': []}
for f in range(40, NF - 2, 3):
    ref = reference(f, 0)
    res['live'].append(score(lives[f], ref)); res['tnr'].append(score(tnr[f], ref)); res['rec'].append(score(outs[f], ref))
e = np.array(ests[30:])
print('%s VX %.1f VY %.1f LAM %.3f ORACLE %d: ' % (path.split('/')[-1], VX, VY, LAM, ORACLE) + '  '.join('%s %.3f' % (k, np.mean(v)) for k, v in res.items())
      + '   motion dy %.2f±%.2f dx %.2f±%.2f' % (e[:, 0].mean(), e[:, 0].std(), e[:, 1].mean(), e[:, 1].std()))
if os.environ.get('SAVE'): np.savez_compressed(os.environ['SAVE'], live=np.array(lives, np.float32), rec=np.array(outs, np.float32))
if OUTG:
    lo, hi = np.percentile(outs[-1], 1), np.percentile(outs[-1], 99)
    fr = []
    for g in range(4, NF, 2):
        a = np.clip((lives[g] - lo) / (hi - lo), 0, 1); b = np.clip((outs[g] - lo) / (hi - lo), 0, 1)
        big = np.hstack([a, np.ones((RH, 4)), b])
        fr.append(Image.fromarray((big * 255).astype(np.uint8)).resize((big.shape[1] * 2, RH * 2), Image.BICUBIC))
    fr[0].save(OUTG, save_all=True, append_images=fr[1:], duration=33, loop=0)
    fr[len(fr) // 2].save(OUTG.replace('.gif', '_mid.png'))
