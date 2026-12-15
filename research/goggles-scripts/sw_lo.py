#!/usr/bin/env python3
"""sw_lo.py — sweep the goggles' receive LO across the channel-filter slope and score the video.

For each LO frequency: run avlive (stats only, no drawing) with AVLIVE_DUMP on the goggles,
pull the raw gain-update dump, and measure the line-fold signal amplitude against the
per-sample noise. Prints one row per offset and the best SNR.
"""
import os, struct, subprocess, sys
import numpy as np

ROOT = os.environ.get('WO_ROOT', os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
GSSH = ROOT + '/work/rtos-exp/bin/gssh.sh'
TICK = 250e6
sys.path.insert(0, ROOT + '/tools')
from lo_word import encode  # noqa: E402

VTX_MHZ = 5917.0


def score(fn, fl_guess=15734.5):
    b = open(fn, 'rb').read()
    if b[:4] != b'AVEV':
        return None
    n, = struct.unpack_from('<I', b, 4)
    fl, = struct.unpack_from('<d', b, 8)
    t0, = struct.unpack_from('<Q', b, 16)
    h0, = struct.unpack_from('<d', b, 24)
    n = min(n, (len(b) - 44) // 9)
    ev = np.frombuffer(b[44:44 + n * 9], dtype=np.dtype([('t', '<u8'), ('x', 'u1')]))
    t = ev['t'].astype(np.float64)
    x = ev['x'].astype(np.float64)
    tc = (t - t0) / TICK
    span = tc[-1] - tc[0]
    dt = np.diff(tc)
    idx = np.concatenate([[0], np.nonzero(dt > 6e-6)[0] + 1])
    end = np.concatenate([idx[1:] - 1, [len(tc) - 1]])
    ts, g = tc[idx], x[end]
    d = np.diff(ts)
    u = g.copy()
    c = np.concatenate([[False], d < 8e-6])
    u[1:][c[1:]] = g[:-1][c[1:]] + (g[1:][c[1:]] - g[:-1][c[1:]]) / 0.55
    u = -u
    Ls = ts * fl - h0
    ph = Ls - np.floor(Ls)
    k = (ph * 96).astype(np.int64) % 96
    acc = np.bincount(k, weights=u, minlength=96)
    cnt = np.maximum(np.bincount(k, minlength=96), 1)
    P = acc / cnt
    resid = u - P[k]
    sig = float(np.ptp(P)); noi = float(resid.std())
    lo, hi = np.percentile(u, 0.5), np.percentile(u, 99.5)
    rail = float(((u <= lo + 2) | (u >= hi - 2)).mean())
    return dict(n=len(ev), span=span, evps=len(ev) / span, fl=fl, sig=sig, noise=noi,
                snr=sig / max(noi, 1e-9), mean=float(u.mean()), p_lo=lo, p_hi=hi,
                rail=rail)


def run(pin, secs, dump):
    cmd = (f'killall -TERM avlive 2>/dev/null; sleep 0.6; cd /record/plugins/bin && '
           f'AVLIVE_DUMP={dump} ./avlive {pin:#x} -1 {secs:g} 0 >/tmp/sw.log 2>&1; '
           f'ls -l {dump}')
    p = subprocess.run([GSSH, cmd], capture_output=True, text=True, timeout=60)
    return p.stdout


def pull(remote, local):
    with open(local, 'wb') as f:
        subprocess.run([GSSH, f'cat {remote}'], stdout=f, timeout=180)
    return os.path.getsize(local)


if __name__ == '__main__':
    offs = [float(a) for a in sys.argv[1:]] or [6, 8, 10, 12, 14, 16]
    rows = []
    for o in offs:
        f = VTX_MHZ + o
        pin = encode(f)
        out = run(pin, 2.5, '/tmp/sw.avev')
        if 'No such file' in out or not out.strip():
            print('%.0f MHz (+%.0f): run failed: %s' % (f, o, out.strip()[-120:]))
            continue
        sz = pull('/tmp/sw.avev', '/tmp/sw.avev')
        s = score('/tmp/sw.avev')
        if s is None:
            print('%.0f MHz (+%.0f): no dump' % (f, o))
            continue
        rows.append((o, s))
        print('+%4.1f MHz  LO %7.1f  %5.0f k ev/s  signal %5.1f  noise %4.1f  SNR %5.2f  range %5.1f..%5.1f  rail %4.1f%%'
              % (o, f, s['evps'] / 1e3, s['sig'], s['noise'], s['snr'], s['p_lo'], s['p_hi'], 100 * s['rail']))
    if rows:
        best = max(rows, key=lambda r: r[1]['snr'] * (1 - 4 * r[1]['rail']))
        print('best: +%.0f MHz (LO %.1f) SNR %.2f' % (best[0], VTX_MHZ + best[0], best[1]['snr']))
