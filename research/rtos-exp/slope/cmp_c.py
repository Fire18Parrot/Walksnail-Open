# cmp_c.py CAPTURE VX VY: export samples (with synthetic motion) -> run stacktest (C) -> score like srrec
# SYN=obj   a bright block (+A, 50 rows x 30 cols) moving +4 columns per field over the scene
# SYN=step  from field EV on, the top half of the picture gets brighter by A (a lamp switching on)
# SYN=jump  from field EV on, the scene jumps by 60 columns (outside the search window: lost tracking)
import sys, os, subprocess, numpy as np
exec(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'srtest.py')).read().split('res =')[0])
S_ = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'sim', 'tmp') + '/'
SYN = os.environ.get('SYN', ''); EV = int(os.environ.get('EV', 75)); A = float(os.environ.get('A', 2.0))
uu = u.copy(); xx = xm.copy()
def obj_box(f): c0 = (40 + 4 * f) % (W - 64) + 32; return 80, 130, c0, c0 + 30
if SYN == 'obj':
    for f in range(NF):
        r0, r1, c0, c1 = obj_box(f); k = (n == f) & (rm >= r0) & (rm < r1) & (xm * W >= c0) & (xm * W < c1); uu[k] += A
elif SYN == 'step':
    uu[(n >= EV) & (rm < 120)] += A
elif SYN == 'jump':
    xx = np.where(n >= EV, (xm + 60.0 / W) % 1, xm)
def ref_at(f):
    r = reference(f, 0).copy()
    if SYN == 'obj': r0, r1, c0, c1 = obj_box(f); r[r0:r1, c0:c1] += A
    elif SYN == 'step' and f >= EV: r[:120] += A
    elif SYN == 'jump' and f >= EV: r = np.roll(r, 60, 1)
    return r
rec = np.zeros(len(uu), dtype=[('g', '<i4'), ('r', '<i2'), ('x', '<f4'), ('u', '<f4')])
rr = np.round(rm).astype(int); ok = (rr >= 0) & (rr < RH)
rec['g'] = n; rec['r'] = rr; rec['x'] = xx; rec['u'] = uu
order = np.argsort(n, kind='stable'); rec[order][ok[order]].tofile(S_ + 'st_in.bin')
out = subprocess.run([S_ + 'stacktest', S_ + 'st_in.bin', S_ + 'st_out.bin'], capture_output=True, text=True); info = out.stderr.strip()
raw = np.fromfile(S_ + 'st_out.bin', np.uint8); rs = 32 + RH * W * 4; k = len(raw) // rs
outs = {}; ex = {}
# live pictures of the modified samples (for fill and for the live score)
u_save, xm_save = u, xm; u, xm = uu, xx
lv = []; prev = None
for f in range(NF): l_ = fill(live_field(f), prev); lv.append(l_); prev = l_
u, xm = u_save, xm_save
for i in range(k):
    b = raw[i * rs:(i + 1) * rs]; g = int(b[:4].view('<i4')[0]); e = b[8:32].view('<f4'); img = b[32:].view('<f4').reshape(RH, W).astype(float)
    img[img < -1e29] = np.nan; outs[g] = fill(img, lv[g]); ex[g] = e
def sc(fs):
    L, C = [], []
    for f in fs:
        if f not in outs: continue
        ref = ref_at(f); L.append(score(lv[f], ref)); C.append(score(outs[f], ref))
    return np.mean(L), np.mean(C)
allf = range(40, NF - 2, 3); post = range(EV + 1, EV + 13)
la, ca = sc(allf); line = '%-5s VX %.0f VY %.0f: live %.3f  C %.3f' % (SYN or 'none', VX, VY, la, ca)
if SYN in ('step', 'jump', 'obj'): lp, cp = sc(post if SYN != 'obj' else range(40, NF - 2)); line += '   | %s live %.3f C %.3f' % ('post' if SYN != 'obj' else 'every', lp, cp)
E = np.array([ex[g] for g in sorted(ex) if g > 30])
line += '   conf med %.1f min %.1f  lost %d  resets/field %.1f  ratio med %.2f max %.2f [%s]' % (np.median(E[:, 2]), E[:, 2].min(), int(E[:, 3].sum()), E[:, 4].mean(), np.median(E[:, 5]), E[:, 5].max(), info.split(', ', 1)[1] if ', ' in info else info)
print(line)
