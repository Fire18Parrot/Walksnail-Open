#!/usr/bin/env python3
"""snapdiff.py DIR -- fresh vs degraded radio: RX duty per ccap capture (in-burst gaps < 30 us),
and BB words / RF registers that differ between the fresh_* and late_* snapshots."""
import sys, re, glob, os, numpy as np
D = sys.argv[1]
def duty(fn):
    d = np.fromfile(fn, np.uint32); ps = float(d[0]); ev = d[1:].reshape(-1, 2)
    t = ev[:, 0] * ps * 1e-6; dt = np.diff(t); span = t[-1] - t[0]
    return dt[dt < 30].sum() / span, len(t) / span * 1000
print('RX duty over time:')
for fn in sorted(glob.glob(f'{D}/*_cc.bin')):
    du, up = duty(fn); print(f'  {os.path.basename(fn):14s} duty {du:.3f}  updates/ms {up:5.1f}')
def bb(fn):
    a = np.fromfile(fn, np.uint32).reshape(-1, 512); return a
f, l = bb(f'{D}/fresh_bb.bin'), bb(f'{D}/late_bb.bin')
print('BB words stable within each snapshot but different between them:')
for w in range(512):
    fv, lv = set(f[:, w]), set(l[:, w])
    if fv != lv and not (len(fv) > 3 or len(lv) > 3):
        print(f'  {w*4:03x}  fresh {" ".join(f"{x:08x}" for x in sorted(fv))}  late {" ".join(f"{x:08x}" for x in sorted(lv))}')
print('BB words varying (>3 values) in only one snapshot:')
for w in range(512):
    fv, lv = set(f[:, w]), set(l[:, w])
    if (len(fv) > 3) != (len(lv) > 3): print(f'  {w*4:03x}  fresh {len(fv)} values  late {len(lv)} values')
for c in (5, 7):
    rd = lambda n: {int(m.group(1), 16): m.group(2).split() for m in re.finditer(r'reg ([0-9a-f]{2}):.*?vals ([0-9a-f ]+)', open(f'{D}/{n}_rf{c}.txt').read())}
    a, b = rd('fresh'), rd('late')
    diff = [r for r in range(128) if a.get(r) != b.get(r)]
    print(f'RF chip {c} differing regs:', ' '.join(f'{r:02x}:{"/".join(a.get(r,["?"]))}->{"/".join(b.get(r,["?"]))}' for r in diff) or 'none')
