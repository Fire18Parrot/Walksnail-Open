# simsharp.py: fit the optimal linear deblur filter (HX taps along the line x HY lines) mapping the reconstructed picture
# to the sharp render, on the first half of a simulated flight; score on the second half.
import sys, os, numpy as np
D = 'sim'; O = np.load('sim/tmp/outs_flight0.npz'); truth = np.load(os.path.join(D, 'truth.npy')); speed = np.load(os.path.join(D, 'meta.npz'))['speed']
C0 = 33; HX = int(os.environ.get('HX', 25)); HY = int(os.environ.get('HY', 3)); NF = len(truth)
def feats(img, ys, xs):
    cols = []
    for dy in range(-(HY // 2), HY // 2 + 1):
        for dx in range(-(HX // 2), HX // 2 + 1):
            cols.append(img[np.clip(ys + dy, 0, 239), np.clip(xs + dx, 0, 191)])
    return np.stack(cols, 1)
def err(a, b):
    a = a[:, C0:].ravel(); b = b[:, C0:].ravel(); A = np.vstack([a, np.ones_like(a)]).T
    coef, *_ = np.linalg.lstsq(A, b, rcond=None); return np.sqrt(np.mean((b - A @ coef) ** 2)) / b.std()
def apply(img, w):
    out = np.zeros_like(img); k = 0
    P = np.pad(img, ((HY // 2, HY // 2), (HX // 2, HX // 2)), mode='edge')
    for dy in range(HY):
        for dx in range(HX): out += w[k] * P[dy:dy + 240, dx:dx + 192]; k += 1
    return out + w[-1]
rng = np.random.default_rng(0); train = np.arange(20, NF // 2); test = np.arange(NF // 2, NF)
filt = {}
for name in ('live', 'stack'):
    X = []; Y = []
    for g in rng.choice(train, 120, replace=False):
        ys = rng.integers(2, 238, 2000); xs = rng.integers(C0, 192, 2000)
        X.append(feats(O[name][g], ys, xs)); Y.append(truth[g][ys, xs])
    X = np.vstack(X); Y = np.concatenate(Y); X = np.hstack([X, np.ones((len(X), 1))])
    lam = 1e-2 * len(X); w = np.linalg.solve(X.T @ X + lam * np.eye(X.shape[1]), X.T @ Y); filt[name] = w
    np.save('sim/tmp/deblur_%s.npy' % name, w)
print('test half (fields %d-%d), error vs the SHARP render (lower is better):' % (test[0], test[-1]))
segs = [(0.0, 0.5, 'hover'), (0.5, 1.6, '1.2 m/s'), (1.6, 3.0, '2.5 m/s'), (3.0, 4.6, '4 m/s'), (4.6, 7, '6 m/s')]
E = {}
for name in ('live', 'stack'):
    E[name] = np.array([err(O[name][g], truth[g]) for g in test])
    E[name + '+deblur'] = np.array([err(apply(O[name][g], filt[name]), truth[g]) for g in test])
print('%-10s' % 'segment' + ''.join('%15s' % k for k in E))
for lo, hi, nm in segs:
    sel = (speed[test] >= lo) & (speed[test] < hi)
    if sel.sum(): print('%-10s' % nm + ''.join('%15.3f' % v[sel].mean() for v in E.values()))
print('%-10s' % 'all' + ''.join('%15.3f' % v.mean() for v in E.values()))
w = filt['stack'][:-1].reshape(HY, HX); print('stack filter, centre line:', np.round(w[HY // 2], 3))
# separable (rank-1) approximation of the fitted filter: vertical HY taps x horizontal HX taps
for name in ('live', 'stack'):
    w = filt[name]; M = w[:-1].reshape(HY, HX); U, S, Vt = np.linalg.svd(M)
    v = U[:, 0] * np.sqrt(S[0]); h = Vt[0] * np.sqrt(S[0])
    if h.sum() < 0: v, h = -v, -h
    w1 = np.r_[np.outer(v, h).ravel(), w[-1]]
    e = np.array([err(apply(O[name][g], w1), truth[g]) for g in test])
    np.savez('sim/tmp/deblur_sep_%s.npz' % name, v=v, h=h, b=w[-1])
    print('%s separable: all %.3f   v %s  h %s' % (name, e.mean(), np.round(v, 3), np.round(h, 3)))
