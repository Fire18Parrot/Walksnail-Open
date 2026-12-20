#!/usr/bin/env python3
"""cfoscore.py DIR -- rank BB register fields whose value depends on the LO offset from the VTX, repeatably
(two runs), relative to their own fluctuation. Fields: 32-bit word, signed/unsigned 16-bit halves, bytes."""
import sys, numpy as np, os
D = sys.argv[1]; offs = ['m12','m8','m4','m2','0','p2','p4','p8','p12','far']
def load(o, r): return np.fromfile(os.path.join(D, f'ms_{o}_{r}.bin'), np.uint32).reshape(-1, 512)
A = {(o, r): load(o, r) for o in offs for r in (1, 2)}
def fields(x):
    out = {}
    for h in (0, 16):
        v = (x >> h) & 0xffff; out[f'h{h//16}u'] = v.astype(float); out[f'h{h//16}s'] = v.astype(np.int16).astype(float)
    for b in range(4):
        v = (x >> (8*b)) & 0xff; out[f'b{b}u'] = v.astype(float); out[f'b{b}s'] = v.astype(np.int8).astype(float)
    out['w'] = x.astype(float); return out
res = []
for w in range(512):
    F = {(o, r): fields(A[(o, r)][:, w]) for o in offs for r in (1, 2)}
    for name in F[(offs[0], 1)]:
        m = np.array([[F[(o, r)][name].mean() for o in offs[:-1]] for r in (1, 2)])
        sd = np.mean([F[(o, r)][name].std() for o in offs for r in (1, 2)]) + 1e-9
        prof = m.mean(0); spread = prof.std()
        if spread == 0: continue
        rep = np.corrcoef(m[0], m[1])[0, 1] if m[0].std() > 0 and m[1].std() > 0 else 0
        rate = np.mean([np.count_nonzero(np.diff(F[(o, 1)][name])) for o in offs]) / 500
        res.append((rep * spread / sd if rep > 0 else 0, rep, spread, sd, rate, w * 4, name, prof))
res.sort(key=lambda r: -r[0])
seen = set()
for s, rep, sp, sd, rate, off, name, prof in res:
    if off in seen: continue
    seen.add(off)
    print(f'0x{off:03x} {name:4s} score {s:7.2f} rep {rep:+.2f} spread {sp:9.2f} sd {sd:9.2f} chg/round {rate:4.2f}  prof ' + ' '.join(f'{v:.4g}' for v in prof))
    if len(seen) >= 30: break
