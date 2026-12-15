# simeval.py SIMDIR [GIF]: live (avlive-style) vs the C stacker (stack.h via stacktest) on a simtrack flight.
# Configs to compare: env CONFIGS="name:ENV=V,ENV=V;name2:..." (default: limits off vs on). Scores are the relative RMS
# error against the true render (after a gain/offset fit, picture columns only), per speed segment.
import sys, os, subprocess, numpy as np
from PIL import Image, ImageDraw

D = sys.argv[1]; GIF = sys.argv[2] if len(sys.argv) > 2 else None
S_ = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'sim', 'tmp') + '/'
ST = os.environ.get('STACKTEST', S_ + 'stacktest')
W, RH, C0 = 192, 240, 33
truth = np.load(os.path.join(D, 'truth.npy')); NF = len(truth)
meta = np.load(os.path.join(D, 'meta.npz')); speed = meta['speed']
R = np.fromfile(os.path.join(D, 'samples.bin'), dtype=[('g', '<i4'), ('r', '<i2'), ('x', '<f4'), ('u', '<f4')])

# ---- live: this field's samples, linear along each line through 48 cells, missing rows held from the last field
order = np.lexsort((R['x'], R['r'], R['g'])); Rs = R[order]
key = Rs['g'].astype(np.int64) * RH + Rs['r']; starts = np.r_[0, np.flatnonzero(np.diff(key)) + 1, len(key)]
live = np.zeros((NF, RH, W), np.float32); prev = np.zeros((RH, W), np.float32)
gx48 = (np.arange(48) + 0.5) / 48; gx = (np.arange(W) + 0.5) / W
cur_g = -1; img = None
for a, b in zip(starts[:-1], starts[1:]):
    g, r = int(Rs['g'][a]), int(Rs['r'][a])
    if g != cur_g:
        if img is not None: live[cur_g] = img; prev = img
        for gg in range(cur_g + 1, g): live[gg] = prev
        img = prev.copy(); cur_g = g
    if b - a >= 2: img[r] = np.interp(gx, gx48, np.interp(gx48, Rs['x'][a:b], Rs['u'][a:b]))
live[cur_g] = img


def run(envs):
    env = dict(os.environ); env.update(envs)
    p = subprocess.run([ST, os.path.join(D, 'samples.bin'), S_ + 'sim_out.bin'], capture_output=True, text=True, env=env)
    raw = np.fromfile(S_ + 'sim_out.bin', np.uint8); rs = 32 + RH * W * 4; k = len(raw) // rs
    out = live.copy(); ex = np.zeros((NF, 6), np.float32)
    for i in range(k):
        b = raw[i * rs:(i + 1) * rs]; g = int(b[:4].view('<i4')[0]); im = b[32:].view('<f4').reshape(RH, W)
        out[g] = np.where(im < -1e29, live[g], im); ex[g] = b[8:32].view('<f4')
    return out, ex, p.stderr.strip()


def err(a, b):
    a = a[:, C0:].ravel(); b = b[:, C0:].ravel()
    A = np.vstack([a, np.ones_like(a)]).T; coef, *_ = np.linalg.lstsq(A, b, rcond=None)
    return np.sqrt(np.mean((b - A @ coef) ** 2)) / b.std()


cfgs = os.environ.get('CONFIGS', 'no limits:CMAX=0,K=0,CMIN=-1e9,LOSTR=0,EDGE=0;limits:')
results = {'live': live}; exs = {}
for item in cfgs.split(';'):
    name, _, kv = item.partition(':')
    envs = dict(x.split('=') for x in kv.split(',') if x)
    results[name], exs[name], info = run(envs)
    print('%-10s %s' % (name, info))
# speed segments
segs = [(0.0, 0.5, 'hover 0.3'), (0.5, 1.6, '1.2 m/s'), (1.6, 3.0, '2.5 m/s'), (3.0, 4.6, '4 m/s'), (4.6, 7, '6 m/s')]
print('%-12s' % 'segment' + ''.join('%12s' % k for k in results))
# best achievable picture: the render averaged over one gain-update window (5.333 us = 16.1 fine columns)
kb = np.ones(16) / 16
tblur = np.apply_along_axis(lambda r: np.convolve(np.r_[r[:8][::-1], r, r[-7:][::-1]], kb, 'valid'), 2, truth)
REF = tblur if os.environ.get('VS', 'blur') == 'blur' else truth
print('scored against the', 'window-blurred render (best achievable)' if REF is tblur else 'sharp render')
E = {k: np.array([err(v[g], REF[g]) for g in range(NF)]) for k, v in results.items()}
for lo, hi, nm in segs:
    sel = (speed >= lo) & (speed < hi); sel[:20] = False
    if sel.sum(): print('%-12s' % ('%s (%d)' % (nm, sel.sum())) + ''.join('%12.3f' % E[k][sel].mean() for k in results))
print('%-12s' % 'all' + ''.join('%12.3f' % E[k][20:].mean() for k in results))
if os.environ.get('SAVE'): np.savez(os.environ['SAVE'], tblur=tblur, **{k.replace(' ', '_').replace('(', '').replace(')', ''): v for k, v in results.items()})
np.savez(S_ + 'simeval_err.npz', speed=speed, **{k.replace(' ', '_'): v for k, v in E.items()})

if GIF:
    names = ['render', 'best possible'] + list(results)
    pics = [truth, tblur] + [results[k] for k in results]
    lo, hi = np.percentile(truth[:, 10:230, C0:], 1), np.percentile(truth[:, 10:230, C0:], 99)
    frames = []
    for g in range(20, NF - 1, int(os.environ.get('GSTEP', 4))):
        tiles = []
        for p in pics:
            m = np.empty((480, W - C0), np.float32); m[0::2] = p[g, :, C0:]; m[1::2] = p[g + 1, :, C0:]
            tiles.append(np.clip((m - lo) / (hi - lo), 0, 1))
        big = np.hstack([np.pad(t, ((0, 0), (0, 3)), constant_values=1) for t in tiles])
        im = Image.fromarray((big * 255).astype(np.uint8)).resize((int(big.shape[1] * 1.1), 300), Image.BICUBIC)
        dr = ImageDraw.Draw(im); tw = im.size[0] / len(pics)
        for i, nm in enumerate(names): dr.text((i * tw + 4, 3), nm, fill=255)
        dr.text((4, 286), '%.1f m/s' % speed[g], fill=255)
        frames.append(im.convert('P', palette=Image.ADAPTIVE, colors=64))
    frames[0].save(GIF, save_all=True, append_images=frames[1:], duration=66, loop=0, optimize=True)
    print('wrote', GIF, len(frames), 'frames')
