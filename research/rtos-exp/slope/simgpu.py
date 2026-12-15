# simgpu.py: the simtrack renderer on the GPU (PyTorch/CUDA), same scene and shading as simtrack.render.
import numpy as np, torch
import simtrack as S

dev = torch.device('cuda' if torch.cuda.is_available() else 'cpu')
F32 = torch.float32


def hsh(a, b):
    h = (a * 374761393 + b * 668265263) & 0xffffffff
    h = ((h ^ (h >> 13)) * 1274126177) & 0xffffffff
    return (h & 0xffff).to(F32) / 65536.0


def albedo_floor(x, y):
    chk = torch.remainder(torch.floor(x / S.TILE) + torch.floor(y / S.TILE), 2) * S.CHKD + S.CHK0
    n = hsh(torch.floor(x * 25).long(), torch.floor(y * 25).long()) * 0.1
    r = torch.sqrt(((x - S.C0[0]) / S.AX) ** 2 + ((y - S.C0[1]) / S.AY) ** 2)
    tape = ((r - 1.13).abs() < 0.012) | ((r - 0.87).abs() < 0.012)
    return torch.where(tape, torch.full_like(x, 0.95), chk + n)


def albedo_wall(u, z, wall):
    a = 0.62 + 0.04 * hsh(torch.floor(u * 8).long(), torch.floor(z * 8).long() + wall * 97)
    pu = torch.remainder(u + wall * 0.7 + S.POFF, S.PPER)
    poster = (pu > 0.25 * S.PPER) & (pu < 0.67 * S.PPER) & (z > 1.0) & (z < 2.2)
    inner = poster & ((z - 1.6).abs() < 0.12)
    a = torch.where(poster, torch.full_like(a, 0.12), a); a = torch.where(inner, torch.full_like(a, 0.9), a)
    a = torch.where(z < 0.12, torch.full_like(a, 0.15), a)
    if wall == 2: a = torch.where(((u - 3.0).abs() < 0.5) & (z < 2.1), torch.full_like(a, 0.3), a)
    return a


_BX = None
def boxes_t():
    global _BX
    if _BX is None:
        C = torch.tensor(np.array([b[0] for b in S.boxes]), dtype=F32, device=dev)
        H = torch.tensor(np.array([b[1] for b in S.boxes]), dtype=F32, device=dev)
        Rs = []
        for b in S.boxes:
            cy, sy = np.cos(b[2]), np.sin(b[2]); Rs.append([[cy, -sy, 0], [sy, cy, 0], [0, 0, 1]])
        _BX = (C, H, torch.tensor(np.array(Rs), dtype=F32, device=dev))
    return _BX


@torch.no_grad()
def render_batch(gs, fov=None):
    fov = S.FOV if fov is None else fov
    """fields gs -> (len(gs), RH_F, RW) numpy float32"""
    B = len(gs); RW, RH = S.RW, S.RH_F
    th = np.tan(fov / 2)
    out = []
    for g in gs:
        par = g & 1
        ys = (torch.arange(RH, device=dev, dtype=F32) * 2 + par + 0.5) / 480; xs = (torch.arange(RW, device=dev, dtype=F32) + 0.5) / RW
        X = (xs * 2 - 1) * th; Y = (1 - ys * 2) * th * 0.75
        Rm = torch.tensor(S.cam_matrix(g), dtype=F32, device=dev)
        d = Rm[:, 0][None, None] + X[None, :, None] * Rm[:, 1][None, None] + Y[:, None, None] * Rm[:, 2][None, None]
        d = d.reshape(-1, 3); d = d / d.norm(dim=1, keepdim=True)
        o = torch.tensor(S.pos[g], dtype=F32, device=dev)
        N = d.shape[0]
        tbest = torch.full((N,), 1e9, device=dev); nrm = torch.zeros(N, 3, device=dev); mat = torch.full((N,), -1, device=dev, dtype=torch.long)
        lp = torch.zeros(N, 3, device=dev)
        for ax in range(3):
            for side, val in ((0, 0.0), (1, S.ROOM[ax])):
                t = (val - o[ax]) / d[:, ax]
                ok = (t > 1e-4) & (t < tbest) & torch.isfinite(t)
                tbest = torch.where(ok, t, tbest)
                nv = torch.zeros(3, device=dev); nv[ax] = 1 if side == 0 else -1
                nrm[ok] = nv; mat[ok] = 10 + ax * 2 + side
        C, H, Rb = boxes_t()
        for bi in range(C.shape[0]):
            R = Rb[bi]; lo_ = (o - C[bi]) @ R; ld = d @ R; h = H[bi]
            t1 = (-h - lo_) / ld; t2 = (h - lo_) / ld
            tn = torch.minimum(t1, t2); tf = torch.maximum(t1, t2)
            tnear, axn = tn.max(1); tfar = tf.min(1).values
            ok = (tnear < tfar) & (tnear > 1e-4) & (tnear < tbest)
            if not bool(ok.any()): continue
            tbest = torch.where(ok, tnear, tbest)
            idx = ok.nonzero().squeeze(1); a_ = axn[idx]
            sg = -torch.sign(ld[idx, a_])
            ln = torch.zeros(idx.numel(), 3, device=dev); ln[torch.arange(idx.numel(), device=dev), a_] = sg
            nrm[idx] = ln @ R.T; mat[idx] = 100 + bi
            lp[idx] = lo_ + tnear[idx, None] * ld[idx]
        P = o + tbest[:, None] * d
        alb = torch.full((N,), 0.5, device=dev)
        f = mat == 14; alb[f] = albedo_floor(P[f, 0], P[f, 1])
        f = mat == 15; alb[f] = 0.82 + 0.18 * ((torch.remainder(P[f, 0], 3) < 0.6) & (torch.remainder(P[f, 1], 2.5) < 0.6)).to(F32)
        for mm, uax, wall in ((10, 1, 0), (11, 1, 1), (12, 0, 2), (13, 0, 3)):
            f = mat == mm; alb[f] = albedo_wall(P[f, uax], P[f, 2], wall)
        for bi in torch.unique(mat[mat >= 100]).tolist():
            sel = (mat == bi).nonzero().squeeze(1); b = S.boxes[bi - 100]; q = lp[sel]; m = b[3]
            if m == 'gate':
                along = q[:, int(np.argmax(b[1]))]
                alb[sel] = torch.where(torch.remainder(torch.floor(along / 0.08), 2) == 0, 0.95, 0.08)
            elif m == 'leg': alb[sel] = 0.2
            elif m == 'pole': alb[sel] = torch.where(torch.remainder(torch.floor(q[:, 2] / 0.2), 2) == 0, 0.9, 0.25)
            else:
                hh = torch.tensor(b[1], dtype=F32, device=dev); e = q.abs() / hh; edge = e.sort(1).values[:, 1] > 0.9
                alb[sel] = torch.where(edge, torch.full_like(q[:, 0], 0.1), 0.55 + 0.1 * hsh(torch.floor(q[:, 0] * 6).long(), torch.floor(q[:, 2] * 6).long()))
        L1 = torch.tensor([0.3, 0.5, 0.81], device=dev); L1 = L1 / L1.norm()
        sh = 0.45 + 0.55 * (nrm @ L1).clamp(0, 1) + 0.15 * (-(nrm @ L1)).clamp(0, 1)
        img = (alb * sh * torch.exp(-tbest / 30)).clamp(0, 1).reshape(RH, RW)
        out.append(img)
    return torch.stack(out).cpu().numpy()
