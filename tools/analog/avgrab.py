#!/usr/bin/env python3
"""avgrab.py — grab one frame (and optionally a raw event dump) from the goggles' avlive.

  avgrab.py GSSH OUT.png [SECONDS] [--pin 0x8888c862] [--sign -1] [--avg N] [--dump FILE]
           [--alpha 0.55] [--persist 0.375] [--frame 1] [--sharp 0.78] [--env K=V ...]

Runs `AVLIVE_STREAM=1 ./avlive ...` on the goggles over the ssh helper, reads AVF0 frames
(u16 w, u16 h, w*h grey bytes) from its stdout, and writes the mean of the last --avg frames.
Stops the plugin's avlive first; the plugin is NOT restarted (call pluginctl afterwards).
"""
import argparse, os, subprocess, sys, time
import numpy as np
from PIL import Image


def u16(b, o):
    return b[o] | (b[o + 1] << 8)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('gssh')
    ap.add_argument('out')
    ap.add_argument('seconds', nargs='?', type=float, default=6.0)
    ap.add_argument('--pin', default='0x8888c862')
    ap.add_argument('--sign', default='-1')
    ap.add_argument('--avg', type=int, default=3)
    ap.add_argument('--dump', default=None)
    ap.add_argument('--alpha', default='0.55')
    ap.add_argument('--persist', default='0.375')
    ap.add_argument('--frame', default='1')
    ap.add_argument('--thr', default='40')
    ap.add_argument('--sharp', default='0.78')
    ap.add_argument('--env', action='append', default=[])
    ap.add_argument('--stack', default=None, help='save the last N raw frames as .npy')
    a = ap.parse_args()

    env = ' '.join(['AVLIVE_STREAM=1'] + [f'{k}' for k in a.env])
    if a.dump:
        env += f' AVLIVE_DUMP={a.dump}'
    args = f'{a.pin} {a.sign} {a.seconds:g} 1 {a.alpha} {a.persist} {a.frame} {a.thr} {a.sharp}'
    cmd = (f'killall -TERM avlive 2>/dev/null; sleep 0.7; cd /record/plugins/bin && '
           f'{env} ./avlive {args} 2>/tmp/avgrab.log')
    p = subprocess.Popen([a.gssh, cmd], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, bufsize=0)
    buf = b''
    frames = []
    while True:
        chunk = p.stdout.read(65536)
        if not chunk:
            break
        buf += chunk
        while True:
            i = buf.find(b'AVF')
            if i < 0:
                buf = buf[-3:]
                break
            if len(buf) - i < 8:
                break
            tag = buf[i:i + 4]
            w = u16(buf, i + 4); h = u16(buf, i + 6)
            need = 8 + w * h
            if len(buf) - i < need:
                break
            img = np.frombuffer(buf[i + 8:i + need], dtype=np.uint8).reshape(h, w)
            frames.append(img.copy())
            if len(frames) > 30:
                frames.pop(0)
            buf = buf[i + need:]
    try:
        p.wait(timeout=5)
    except subprocess.TimeoutExpired:
        p.kill()
    if not frames:
        print('no frames (see /tmp/wo/avgrab.log)')
        return 1
    n = max(1, min(a.avg, len(frames)))
    acc = np.zeros_like(frames[-1], dtype=np.float32)
    for f in frames[-n:]:
        acc += f
    out = (acc / n).clip(0, 255).astype(np.uint8)
    Image.fromarray(out).save(a.out)
    if a.stack:
        np.save(a.stack, np.stack(frames[-min(len(frames), 24):]))
    print(f'{len(frames)} frames, {out.shape[1]}x{out.shape[0]}, saved {a.out}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
