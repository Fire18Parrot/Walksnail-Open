# simtrack.py OUTDIR [SECONDS]: render a whoop race track from a flying FPV camera (60 interlaced fields/s) and encode
# every field into gain samples the way the goggles receive analog video (see simencode below).
# Writes OUTDIR/truth.npy (fields x 240 x 192, clean picture in sample units), OUTDIR/samples.bin (stacktest records),
# OUTDIR/meta.npz (per-field speed / yaw rate / roll), OUTDIR/render_*.png previews.
import sys, os, numpy as np

OUT = sys.argv[1]; SECS = float(sys.argv[2]) if len(sys.argv) > 2 else 12.0
os.makedirs(OUT, exist_ok=True)
RW = 640                     # rendered columns per active line
RH_F = 240                   # active rows per field
FLINE = 15734.264            # line rate (Hz)
LINES = 525
rng = np.random.default_rng(1 + int(os.environ.get('SEED', 0)))

# ------------------------------------------------------------------ scene
ROOM = (12.0, 8.0, 3.0)
C0 = np.array([6.0, 4.0]); AX, AY = 4.3, 2.6              # oval racing line (m)
ZB, NG, TILE, CHK0, CHKD, PPER, POFF, FOV = 0.75, 6, 1.0, 0.38, 0.14, 2.4, 0.0, np.radians(118)
SEED = int(os.environ.get('SEED', 0))                     # 0: the reference flight; other seeds: randomised scenes
if SEED:
    rs = np.random.default_rng(SEED)
    C0 = np.array([6.0 + rs.uniform(-0.6, 0.6), 4.0 + rs.uniform(-0.4, 0.4)]); AX, AY = rs.uniform(3.4, 4.6), rs.uniform(1.9, 3.0)
    ZB, NG, TILE = rs.uniform(0.55, 1.1), int(rs.integers(3, 9)), rs.uniform(0.4, 1.5)
    CHK0, CHKD = rs.uniform(0.2, 0.5), rs.uniform(0.0, 0.3)
    PPER, POFF, FOV = rs.uniform(1.5, 3.5), rs.uniform(0, 3), np.radians(rs.uniform(100, 130))


def path(th):
    p = np.stack([C0[0] + AX * np.cos(th), C0[1] + AY * np.sin(th), ZB + 0.18 * np.sin(3 * th)], -1)
    return p


def dpath(th, e=1e-4): return (path(th + e) - path(th - e)) / (2 * e)


boxes = []   # (center xyz, half sizes xyz, yaw, material)
for i in range(NG):
    th = 2 * np.pi * (i + 0.5) / NG
    c = path(th); t = dpath(th); yaw = np.arctan2(t[1], t[0])          # gate plane perpendicular to the path
    zc = c[2]; ho = 0.32; bar = 0.035                                   # opening 0.64 m, bar half thickness
    # local frame: x along path (thin), y across, z up
    for (yy, zz, hy, hz) in ((0, zc + ho + bar, ho + 2 * bar, bar), (0, zc - ho - bar, ho + 2 * bar, bar),
                             (ho + bar, zc, bar, ho), (-ho - bar, zc, bar, ho)):
        off = np.array([-np.sin(yaw) * yy, np.cos(yaw) * yy, 0])
        boxes.append((np.array([c[0], c[1], zz]) + off, np.array([bar, hy, hz]), yaw, 'gate'))
    for yy in (ho + bar, -ho - bar):                                     # legs to the floor
        off = np.array([-np.sin(yaw) * yy, np.cos(yaw) * yy, 0]); hz = (zc - ho - 2 * bar) / 2
        boxes.append((np.array([c[0], c[1], hz]) + off, np.array([0.02, 0.02, hz]), yaw, 'leg'))
# obstacles: a table, crates, a flag pole, inside and outside the oval
for (x, y, sx, sy, sz, yaw, m) in ((6.0, 4.0, 0.8, 0.5, 0.38, 0.3, 'crate'), (6.0, 4.0, 0.25, 0.25, 0.9, 0.0, 'pole'),
                                  (1.0, 1.0, 0.4, 0.4, 0.4, 0.5, 'crate'), (11.0, 7.0, 0.5, 0.3, 0.5, -0.4, 'crate'),
                                  (11.2, 1.2, 0.6, 0.6, 0.35, 0.2, 'crate'), (0.9, 6.8, 0.3, 0.6, 0.7, 0.1, 'crate'),
                                  (3.2, 4.0, 0.05, 0.05, 1.2, 0.0, 'pole'), (8.8, 4.0, 0.05, 0.05, 1.2, 0.0, 'pole')) if not SEED else \
        [(rs.uniform(0.5, 11.5), rs.uniform(0.5, 7.5), rs.uniform(0.1, 0.7), rs.uniform(0.1, 0.7), rs.uniform(0.1, 1.0), rs.uniform(0, 3),
          'crate' if rs.uniform() < 0.7 else 'pole') for _ in range(int(rs.integers(4, 14)))]:
    if SEED and m == 'pole': sx = sy = min(sx, 0.08); sz = max(sz, 0.6)
    if SEED and np.hypot((x - C0[0]) / AX, (y - C0[1]) / AY) > 0.8 and np.hypot((x - C0[0]) / AX, (y - C0[1]) / AY) < 1.2: continue   # off the racing line
    boxes.append((np.array([x, y, sz]), np.array([sx, sy, sz]), yaw, m))


def hsh(a, b):
    """cheap hash noise in [0, 1) from integer lattice coords"""
    h = (a * 374761393 + b * 668265263) & 0xffffffff
    h = ((h ^ (h >> 13)) * 1274126177) & 0xffffffff
    return (h & 0xffff) / 65536.0


def albedo_floor(x, y):
    chk = ((np.floor(x / TILE) + np.floor(y / TILE)) % 2) * CHKD + CHK0
    n = hsh(np.floor(x * 25).astype(np.int64), np.floor(y * 25).astype(np.int64)) * 0.1
    # racing line tape: white edges 0.55 m either side of the oval
    r = np.sqrt(((x - C0[0]) / AX) ** 2 + ((y - C0[1]) / AY) ** 2)
    tape = (np.abs(r - 1.13) < 0.012) | (np.abs(r - 0.87) < 0.012)
    a = chk + n
    return np.where(tape, 0.95, a)


def albedo_wall(u, z, wall):
    a = 0.62 + 0.04 * hsh(np.floor(u * 8).astype(np.int64), np.floor(z * 8).astype(np.int64) + wall * 97)
    # posters: dark rectangles with a bright inner stripe every 2.4 m
    pu = np.mod(u + wall * 0.7 + POFF, PPER)
    poster = (pu > 0.25 * PPER) & (pu < 0.67 * PPER) & (z > 1.0) & (z < 2.2)
    inner = poster & (np.abs(z - 1.6) < 0.12)
    a = np.where(poster, 0.12, a); a = np.where(inner, 0.9, a)
    a = np.where(z < 0.12, 0.15, a)                                    # skirting board
    door = (wall == 2) & (np.abs(u - 3.0) < 0.5) & (z < 2.1)
    return np.where(door, 0.3, a)


def render(cam, Rm, fov=None, parity=0):
    fov = FOV if fov is None else fov
    """grey picture of one field: RH_F rows (frame rows 2r+parity of 480) x RW columns, values 0..1"""
    ys = (np.arange(RH_F) * 2 + parity + 0.5) / 480; xs = (np.arange(RW) + 0.5) / RW
    th = np.tan(fov / 2)
    X = (xs * 2 - 1) * th; Y = (1 - ys * 2) * th * 0.75
    d = Rm[:, 0][None, None, :] + X[None, :, None] * Rm[:, 1][None, None, :] + Y[:, None, None] * Rm[:, 2][None, None, :]
    # barrel distortion like a whoop lens: push the edges outward
    d = d.reshape(-1, 3); d /= np.linalg.norm(d, axis=1, keepdims=True)
    o = cam
    tbest = np.full(len(d), 1e9); nrm = np.zeros_like(d); mat = np.full(len(d), -1); lp = np.zeros_like(d)
    # room planes (inside of a box)
    for ax in range(3):
        for side, val in ((0, 0.0), (1, ROOM[ax])):
            with np.errstate(divide='ignore', invalid='ignore'):
                t = (val - o[ax]) / d[:, ax]
            ok = (t > 1e-4) & (t < tbest)
            tbest = np.where(ok, t, tbest)
            nv = np.zeros(3); nv[ax] = 1 if side == 0 else -1
            nrm[ok] = nv; mat[ok] = 10 + ax * 2 + side
    # oriented boxes
    for bi, (c, h, yaw, m) in enumerate(boxes):
        cy, sy = np.cos(yaw), np.sin(yaw)
        R = np.array([[cy, -sy, 0], [sy, cy, 0], [0, 0, 1]])
        lo_ = (o - c) @ R; ld = d @ R
        with np.errstate(divide='ignore', invalid='ignore'):
            t1 = (-h - lo_) / ld; t2 = (h - lo_) / ld
        tn = np.minimum(t1, t2); tf = np.maximum(t1, t2)
        tnear = tn.max(1); tfar = tf.min(1)
        ok = (tnear < tfar) & (tnear > 1e-4) & (tnear < tbest)
        if not ok.any(): continue
        tbest = np.where(ok, tnear, tbest)
        axn = tn[ok].argmax(1); sg = -np.sign(ld[ok][np.arange(ok.sum()), axn])
        ln = np.zeros((ok.sum(), 3)); ln[np.arange(ok.sum()), axn] = sg
        nrm[ok] = ln @ R.T; mat[ok] = 100 + bi
        lp[ok] = lo_ + tnear[ok, None] * ld[ok]
    P = o + tbest[:, None] * d
    alb = np.full(len(d), 0.5)
    f = mat == 10 + 4                                                   # floor z = 0
    alb[f] = albedo_floor(P[f, 0], P[f, 1])
    f = mat == 10 + 5; alb[f] = 0.82 + 0.18 * ((np.mod(P[f, 0], 3) < 0.6) & (np.mod(P[f, 1], 2.5) < 0.6))   # ceiling lights
    for mm, uax, wall in ((10, 1, 0), (11, 1, 1), (12, 0, 2), (13, 0, 3)):
        f = mat == mm; alb[f] = albedo_wall(P[f, uax], P[f, 2], wall)
    bmask = mat >= 100
    if bmask.any():
        idx = np.flatnonzero(bmask); bis = mat[idx] - 100
        for bi in np.unique(bis):
            sel = idx[bis == bi]; c, h, yaw, m = boxes[bi]; q = lp[sel]
            if m == 'gate':                                             # checkered tape along the bar
                along = q[:, np.argmax(h)]
                alb[sel] = np.where(np.mod(np.floor(along / 0.08), 2) == 0, 0.95, 0.08)
            elif m == 'leg': alb[sel] = 0.2
            elif m == 'pole': alb[sel] = np.where(np.mod(np.floor(q[:, 2] / 0.2), 2) == 0, 0.9, 0.25)
            else:                                                       # crate: planks with dark gaps
                e = np.abs(q) / h; edge = (np.sort(e, 1)[:, 1] > 0.9)
                alb[sel] = np.where(edge, 0.1, 0.55 + 0.1 * hsh(np.floor(q[:, 0] * 6).astype(np.int64), np.floor(q[:, 2] * 6).astype(np.int64)))
    L1 = np.array([0.3, 0.5, 0.81]); L1 /= np.linalg.norm(L1)
    sh = 0.45 + 0.55 * np.clip(nrm @ L1, 0, 1) + 0.15 * np.clip(-nrm @ L1, 0, 1)
    img = alb * sh * np.exp(-tbest / 30)
    return np.clip(img, 0, 1).reshape(RH_F, RW)


# ------------------------------------------------------------------ flight
NFLD = int(SECS * 60)
segs = [(0.0, 0.3), (2.0, 1.2), (4.5, 2.5), (7.0, 4.0), (9.5, 6.0), (11.0, 1.5)]   # (from s, speed m/s)
if SEED:
    sp = rs.permutation([0.3, 0.8, 1.5, 2.5, 3.5, 5.0, 6.5]); segs = [(i * SECS / len(sp), v) for i, v in enumerate(sp)]
def speed(t):
    v = segs[0][1]
    for t0, s in segs:
        if t >= t0: v = s
    return v
# smooth the speed steps over 0.5 s
tt = np.arange(NFLD) / 59.94; vv = np.array([speed(t) for t in tt]); k = np.ones(30) / 30
vv = np.convolve(np.r_[np.full(15, vv[0]), vv, np.full(14, vv[-1])], k, 'valid')
th = np.zeros(NFLD); th[0] = -0.3
for i in range(1, NFLD): th[i] = th[i - 1] + vv[i] / 59.94 / np.linalg.norm(dpath(th[i - 1]))
pos = path(th); tang = dpath(th); tang /= np.linalg.norm(tang, axis=1, keepdims=True)
yaw = np.unwrap(np.arctan2(tang[:, 1], tang[:, 0])); yawrate = np.gradient(yaw) * 59.94
bank = np.arctan(vv * yawrate / 9.81)                                   # coordinated turn
climb = np.arctan2(tang[:, 2], np.hypot(tang[:, 0], tang[:, 1]))
jit = np.cumsum(rng.normal(0, 0.002, (NFLD, 3)), 0); jit -= np.convolve(jit[:, 0], np.ones(31) / 31, 'same')[:, None] * 0  # small drift
jit = rng.normal(0, 0.0025, (NFLD, 3))                                  # prop vibration
UPTILT = np.radians(12)


def cam_matrix(i):
    ya, pi, ro = yaw[i] + jit[i, 0], climb[i] + UPTILT - 0.08 * vv[i] / 6 + jit[i, 1], bank[i] + jit[i, 2]
    f = np.array([np.cos(pi) * np.cos(ya), np.cos(pi) * np.sin(ya), np.sin(pi)])
    r0 = np.array([np.sin(ya), -np.cos(ya), 0.0]); u0 = np.cross(r0, f)
    r = np.cos(ro) * r0 - np.sin(ro) * u0; u = np.sin(ro) * r0 + np.cos(ro) * u0
    return np.stack([f, r, u], 1)


# ------------------------------------------------------------------ analog encoding
# NTSC line: x in [0, 1) of 63.556 us. Front porch 0..0.024, sync 0.024..0.098 (-40 IRE), back porch to XA (0 IRE),
# active XA..1 (7.5 + 92.5 * luma IRE). Frame = 525 lines; field 0 active lines 20..259, field 1 lines 282..521.
XA = 10.9 / 63.556
NS = 1024                                    # signal samples per line
xs_line = (np.arange(NS) + 0.5) / NS
blank_line = np.where((xs_line >= 0.024) & (xs_line < 0.098), -40.0, 0.0)
act = xs_line >= XA; ac = (xs_line[act] - XA) / (1 - XA) * RW - 0.5
UPER = 5.3333e-6; SLOT = 20.97e-3; GAP = 0.081e-3
NOISE = float(os.environ.get('NOISE', 0.18)); QSTEP = float(os.environ.get('QSTEP', 0.02))   # calibrated on slope/lg/p10_2


def ire_to_u(ire): return (ire - 40.0) / 30.0


def line_signal(img_row):
    s = blank_line.copy()
    s[act] = 7.5 + 92.5 * np.interp(ac, np.arange(RW), img_row)
    return s


# fine-grid truth columns (192 per line) in sample units
GX = (np.arange(192) + 0.5) / 192
def truth_row(img_row):
    s = line_signal(img_row); return ire_to_u(np.interp(GX, xs_line, s))


def render_field(g):
    return render(pos[g], cam_matrix(g), parity=g & 1).astype(np.float32)


def lines_signal(img):
    """all rows of a field at once: (RH_F, NS) IRE"""
    j0 = np.clip(np.floor(ac).astype(int), 0, RW - 2); fw = np.clip(ac - j0, 0, 1)
    s = np.tile(blank_line, (img.shape[0], 1))
    s[:, act] = 7.5 + 92.5 * (img[:, j0] * (1 - fw) + img[:, j0 + 1] * fw)
    return s


if __name__ == '__main__':
    import multiprocessing as mp
    from PIL import Image
    cache = os.path.join(OUT, 'renders.npy')
    if os.path.exists(cache) and not os.environ.get('RERENDER'):
        imgs = list(np.load(cache).astype(np.float32) / 255)
    else:
        try:
            import torch, simgpu
            if not torch.cuda.is_available() or os.environ.get('CPU'): raise ImportError
            imgs = []
            for a in range(0, NFLD, 16): imgs.extend(list(simgpu.render_batch(list(range(a, min(a + 16, NFLD))))))
            print('rendered on', torch.cuda.get_device_name(0), flush=True)
        except ImportError:
            with mp.Pool(int(os.environ.get('JOBS', 4))) as pool:
                imgs = pool.map(render_field, range(NFLD), chunksize=4)
        np.save(cache, (np.array(imgs) * 255 + 0.5).astype(np.uint8))
    print('rendered', NFLD, 'fields', flush=True)
    gi = np.clip((GX * NS - 0.5), 0, NS - 1); g0 = np.minimum(np.floor(gi).astype(int), NS - 2); gw = gi - g0
    truth = np.zeros((NFLD, RH_F, 192), np.float32)
    for g in range(0, NFLD, 60): Image.fromarray((imgs[g] * 255).astype(np.uint8)).resize((RW, 480)).save(os.path.join(OUT, 'render_%04d.png' % g))
    out = {k: [] for k in 'grxut'}
    slot_end = SLOT; next_upd = rng.uniform(0, UPER)
    for fr in range(NFLD // 2):
        sig = np.tile(blank_line, (LINES, 1))
        for par, base in ((0, 20), (1, 282)):
            g = fr * 2 + par; L_ = lines_signal(imgs[g]); sig[base:base + RH_F] = L_
            truth[g] = ire_to_u(L_[:, g0] * (1 - gw) + L_[:, g0 + 1] * gw)
        flat = sig.ravel(); cs = np.r_[0, np.cumsum(flat)]
        t0f = fr * LINES / FLINE; t1f = (fr + 1) * LINES / FLINE
        ts = []
        while next_upd < t1f:
            if next_upd >= slot_end:
                slot_start = slot_end + GAP; slot_end = slot_start + SLOT; next_upd = slot_start + rng.uniform(0, UPER); continue
            ts.append(next_upd); next_upd += UPER
        ts = np.array(ts); ts = ts[ts - UPER >= t0f]
        a = (ts - UPER - t0f) * FLINE * NS; b = (ts - t0f) * FLINE * NS
        ai, bi = np.floor(a).astype(int), np.floor(b).astype(int)
        v = (cs[np.minimum(bi, len(flat))] - cs[np.minimum(ai, len(flat))]) / np.maximum(bi - ai, 1)
        u = ire_to_u(v) + rng.normal(0, NOISE, len(v))
        if QSTEP > 0: u = np.round(u / QSTEP) * QSTEP
        Lc = (ts - UPER / 2 - t0f) * FLINE; li = np.floor(Lc).astype(int); x = Lc - li
        for par, base in ((0, 20), (1, 282)):
            k = (li >= base) & (li < base + RH_F)
            out['g'].append(np.full(k.sum(), fr * 2 + par)); out['r'].append(li[k] - base); out['x'].append(x[k]); out['u'].append(u[k]); out['t'].append(ts[k])
    t = np.concatenate(out['t']); o = np.argsort(t, kind='stable')
    R = np.zeros(len(t), dtype=[('g', '<i4'), ('r', '<i2'), ('x', '<f4'), ('u', '<f4')])
    for k_ in 'grxu': R[k_] = np.concatenate(out[k_])[o]
    R.tofile(os.path.join(OUT, 'samples.bin'))
    np.save(os.path.join(OUT, 'truth.npy'), truth)
    np.savez(os.path.join(OUT, 'meta.npz'), speed=vv, yawrate=yawrate, bank=bank)
    print('fields %d, samples %d (%.1f per active line), noise %.2f' % (NFLD, len(R), len(R) / NFLD / RH_F, NOISE))
