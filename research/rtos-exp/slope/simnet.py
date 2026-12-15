# simnet.py: train a small CNN that restores the stacked analog picture towards the sharp render.
# Training: randomised flights sim_s1..sim_sN (simtrack SEED=n + simeval SAVE). Test: the reference flight sim/ (held out).
# Inputs per field: stacked picture, live picture, previous stacked field. Output: stacked + learned correction.
# Runs on the GPU (CUDA). Env: CH (channels), NL (layers), STEPS, TAG.
import os, sys, glob, time, numpy as np, torch, torch.nn as nn

dev = torch.device('cuda')
C0 = 33; CH = int(os.environ.get('CH', 24)); NL = int(os.environ.get('NL', 5)); STEPS = int(os.environ.get('STEPS', 4000))
TAG = os.environ.get('TAG', 'net%d_%d' % (CH, NL))
torch.manual_seed(0); rng = np.random.default_rng(0)


def load(d, outs):
    O = np.load(outs); T = np.load(os.path.join(d, 'truth.npy'))
    st, lv = O['stack'][:, :, C0:], O['live'][:, :, C0:]
    prev = np.concatenate([st[:1], st[:-1]])
    X = np.stack([st, lv, prev], 1).astype(np.float16)              # fields x 3 x 240 x 159
    return X, T[:, :, C0:].astype(np.float16), np.load(os.path.join(d, 'meta.npz'))['speed']


class Net(nn.Module):
    def __init__(s, ch, nl):
        super().__init__()
        L = [nn.Conv2d(3, ch, (3, 5), padding=(1, 2)), nn.ReLU()]
        for _ in range(nl - 2): L += [nn.Conv2d(ch, ch, (3, 5), padding=(1, 2)), nn.ReLU()]
        L += [nn.Conv2d(ch, 1, (3, 5), padding=(1, 2))]
        s.f = nn.Sequential(*L)
    def forward(s, x): return x[:, :1] + s.f(x)


def err(a, b):
    a = a.ravel(); b = b.ravel(); A = np.vstack([a, np.ones_like(a)]).T
    coef, *_ = np.linalg.lstsq(A, b, rcond=None); return np.sqrt(np.mean((b - A @ coef) ** 2)) / b.std()


if __name__ == '__main__':
    dirs = sorted(d for d in glob.glob('sim_s*') if os.path.exists(os.path.join(d, 'outs.npz')))
    print('training flights:', dirs)
    data = [load(d, os.path.join(d, 'outs.npz')) for d in dirs]
    Xte, Tte, spd = load('sim', 'sim/tmp/outs_flight0.npz')
    net = Net(CH, NL).to(dev); nparam = sum(p.numel() for p in net.parameters())
    macs = sum(m.weight.numel() for m in net.modules() if isinstance(m, nn.Conv2d))
    print('%s: %d parameters, %d MAC per pixel, %.0f M MAC per field' % (TAG, nparam, macs, macs * 240 * 159 / 1e6))
    opt = torch.optim.Adam(net.parameters(), 2e-3); sched = torch.optim.lr_scheduler.CosineAnnealingLR(opt, STEPS)
    B, PH, PW = 16, 96, 96; t0 = time.time()
    for it in range(STEPS):
        xs, ts = [], []
        for _ in range(B):
            X, T, _ = data[rng.integers(len(data))]; g = rng.integers(20, len(X)); y = rng.integers(0, 240 - PH); x = rng.integers(0, 159 - PW)
            xs.append(X[g, :, y:y + PH, x:x + PW]); ts.append(T[g, y:y + PH, x:x + PW])
        xb = torch.tensor(np.stack(xs), dtype=torch.float32, device=dev); tb = torch.tensor(np.stack(ts), dtype=torch.float32, device=dev)[:, None]
        loss = (net(xb) - tb).abs().mean()
        opt.zero_grad(); loss.backward(); opt.step(); sched.step()
        if it % 1000 == 0: print('step %d loss %.4f (%.0f s)' % (it, loss.item(), time.time() - t0), flush=True)
    torch.save(net.state_dict(), 'sim/tmp/%s.pt' % TAG)
    # test on the held-out reference flight
    net.eval(); pred = np.zeros(Tte.shape, np.float32)
    with torch.no_grad():
        for a in range(0, len(Xte), 32):
            pred[a:a + 32] = net(torch.tensor(Xte[a:a + 32], dtype=torch.float32, device=dev))[:, 0].cpu().numpy()
    np.save('sim/tmp/pred_%s.npy' % TAG, pred)
    segs = [(0.0, 0.5, 'hover'), (0.5, 1.6, '1.2 m/s'), (1.6, 3.0, '2.5 m/s'), (3.0, 4.6, '4 m/s'), (4.6, 7, '6 m/s')]
    T32 = Tte.astype(np.float32); E = {'stack': [], 'stack+filter': [], TAG: []}
    f = np.load('sim/tmp/deblur_sep_stack.npz'); v, h = f['v'], f['h']
    def lin(img):                                                    # the separable filter now in avlive
        P = np.pad(img, ((1, 1), (12, 12)), mode='edge'); V = v[0] * P[:-2] + v[1] * P[1:-1] + v[2] * P[2:]
        return sum(h[k] * V[:, k:k + img.shape[1]] for k in range(25))
    for g in range(20, len(T32)):
        st = Xte[g, 0].astype(np.float32)
        E['stack'].append(err(st, T32[g])); E['stack+filter'].append(err(lin(st), T32[g])); E[TAG].append(err(pred[g], T32[g]))
    E = {k: np.array(v) for k, v in E.items()}; sp = spd[20:]
    print('held-out flight, error vs the SHARP render:')
    for lo, hi, nm in segs:
        sel = (sp >= lo) & (sp < hi)
        if sel.sum(): print('  %-8s' % nm + ''.join('  %s %.3f' % (k, v[sel].mean()) for k, v in E.items()))
    print('  %-8s' % 'all' + ''.join('  %s %.3f' % (k, v.mean()) for k, v in E.items()))
