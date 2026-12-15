#!/usr/bin/env python3
"""wsdr_ref2.py — analog FPV preview from the RTL8812EU, gapped 10 MS/s, colour, line-locked.

Why gapped: on this USB 2 link only 2.5 MS/s runs continuously, and that aliases the ±3.1 MHz
FM deviation (no detail, no colour). 10 MS/s works in gapped mode: 8192-sample banks, ~34 % of
real time, 635 composite samples per line, colour subcarrier inside Nyquist.

Each bank is rastered on its own: the line phase comes from folding the bank at the line rate,
the row from vertical sync, and the advance across the inter-bank gap from a calibrated
constant. Colour: the burst phase on each line gives the hue reference.

  python3 wsdr_ref2.py                     # window (spawns the stream)
  python3 wsdr_ref2.py --no-spawn --file CAPTURE --snap out.png --seconds 2
"""
import argparse, os, signal, subprocess, sys, time
from collections import deque
import numpy as np
from PIL import Image

FS = 10e6
FL = 15734.264
T = FS / FL                 # 635.57 samples per line
BANK = 8192
ACT0 = 94                   # active video start after the sync edge (9.4 us)
ACTW = 526                  # active line length (52.6 us)
OUT_W = 640
FIELD_ROWS = 240
ROW0 = 22
FSC = 3.579545e6            # NTSC colour subcarrier


def demod(iq):
    z = iq.astype(np.complex64)
    return -np.angle(z[1:] * np.conj(z[:-1])).astype(np.float32)


def lp(x, cut, n=31):
    fc = cut / (FS / 2.0)
    k = np.arange(n) - n // 2
    h = np.sinc(fc * k) * np.hamming(n)
    h /= h.sum()
    return np.convolve(x, h, 'same')


class Bank:
    """Raster one 8192-sample bank into lines: sync phase, vsync, luma and chroma."""

    def __init__(self):
        self.sync = np.zeros(0)
        self.rows = []       # list of (row, Y, I, Q) arrays, row = -1 if unknown

    def process(self, bank):
        d = demod(bank)
        L = len(d)
        # ---- line phase: fold the bank at the line rate, take the sync trough
        ph = (np.arange(L) % T) / T
        b = (ph * 128).astype(np.int64) % 128
        acc = np.bincount(b, weights=d, minlength=128)
        cnt = np.maximum(np.bincount(b, minlength=128), 1)
        prof = acc / cnt
        p0 = float(np.argmin(prof)) / 128.0 * T
        # ---- lines that fit in this bank
        k0 = int(np.ceil((p0 + 0) )) if False else 0
        starts = []
        s = p0
        while s + ACT0 + ACTW + 2 < L:
            starts.append(int(s))
            s += T
        if not starts:
            return None
        # ---- extract active video and burst for each line
        comp = lp(d, 4.3e6, 21)                       # composite, no chroma loss
        out = []
        for st in starts:
            seg = comp[st:st + ACT0 + ACTW + 2]
            if len(seg) < ACT0 + ACTW:
                continue
            # burst: the back porch, ~5.6..9.2 us after the sync edge
            b0, b1 = int(4.7e-6 * FS), int(9.0e-6 * FS)
            burst = seg[b0:b1]
            tt = np.arange(len(burst)) / FS
            zb = burst * np.exp(-2j * np.pi * FSC * tt)
            bz = zb.mean()
            bph = np.angle(bz) if abs(bz) > 1e-6 else 0.0
            # composite -> resample the active window to OUT_W
            act = seg[ACT0:ACT0 + ACTW]
            idx = np.linspace(0, ACTW - 1, OUT_W)
            c = np.interp(idx, np.arange(ACTW), act)
            # luma: composite low-passed; chroma: demodulated at the subcarrier
            Y = lp(c.astype(np.float32), 3.0e6, 15)
            tt2 = (np.arange(OUT_W) * (ACTW / OUT_W)) / FS
            ch = c * np.exp(-2j * np.pi * FSC * tt2 - 1j * bph)
            I = lp(ch.real.astype(np.float32), 1.3e6, 15)
            Q = lp(ch.imag.astype(np.float32), 1.3e6, 15)
            # vsync test on the whole line: mostly below the mid level
            thr = float(np.percentile(comp, 35))
            lowfrac = float((seg < thr).mean())
            out.append((lowfrac, Y, I, Q))
        return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--file', default='/tmp/wsdr_ref2')
    ap.add_argument('--channel', default='183')
    ap.add_argument('--rate', default='3')
    ap.add_argument('--igi', default='0')
    ap.add_argument('--snap', default=None)
    ap.add_argument('--no-spawn', action='store_true')
    ap.add_argument('--window', action='store_true')
    ap.add_argument('--seconds', type=float, default=0)
    ap.add_argument('--gap-lines', type=float, default=24.8)
    a = ap.parse_args()

    cs = a.file + '.cs16'
    proc = None
    if not a.no_spawn:
        for p in (cs, a.file + '.json'):
            try: os.unlink(p)
            except FileNotFoundError: pass
        cmd = ['build/wsdr_cu', 'stream', '--pid', '0xa81a', '--channel', a.channel,
               '--rate', a.rate, '--gapped', '--igi', a.igi, '--no-cca',
               '--seconds', '86400', '--path', 'a', '--out', a.file]
        proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for _ in range(300):
            if os.path.exists(cs): break
            time.sleep(0.1)

    Y = np.zeros((FIELD_ROWS, OUT_W), np.float32)
    I = np.zeros_like(Y); Q = np.zeros_like(Y)
    warm = np.zeros((FIELD_ROWS, OUT_W), bool)
    row = 999
    ylo, yhi = 0.0, 1.0
    frames = 0
    off = 0
    t0 = time.time()
    last_print = 0.0
    win = None
    bw = Bank()
    try:
        while True:
            sz = os.path.getsize(cs) if os.path.exists(cs) else 0
            if sz - off >= BANK * 4:
                with open(cs, 'rb') as f:
                    f.seek(off)
                    raw = f.read(((sz - off) // (BANK * 4)) * BANK * 4)
                off += len(raw)
                iq = np.frombuffer(raw, dtype='<i2').astype(np.float32)
                z = iq[0::2] + 1j * iq[1::2]
                for b in range(len(z) // BANK):
                    bank = z[b * BANK:(b + 1) * BANK]
                    lines = bw.process(bank)
                    if not lines: continue
                    for lowfrac, y, i_, q_ in lines:
                        if lowfrac > 0.60:
                            if row > 100:
                                frames += 1
                                warm[:] = True
                            row = 0
                            continue
                        if ROW0 <= row < ROW0 + FIELD_ROWS:
                            r = int(row) - ROW0
                            Y[r] = y; I[r] = i_; Q[r] = q_; warm[r] = True
                        row += 1
                    # advance across the inter-bank gap
                    row += a.gap_lines
                # levels from the accumulated Y
                m = warm.any(axis=1)
                if m.sum() > 40:
                    p2, p98 = np.percentile(Y[m], [2, 98])
                    if p98 - p2 > 1e-4:
                        if yhi - ylo < 1e-4: ylo, yhi = p2, p98
                        else:
                            ylo = 0.9 * ylo + 0.1 * p2; yhi = 0.9 * yhi + 0.1 * p98
            if frames:
                frames = 0
                yy = np.clip((Y - ylo) / max(yhi - ylo, 1e-4), 0, 1)
                rgb = np.dstack([yy, yy, yy])
                # simple NTSC decode: R = Y + 1.14 I, G = Y - 0.58 I - 0.39 Q, B = Y + 2.03 Q
                iq_scale = (yhi - ylo) * 0.35
                iv = np.clip(I / max(iq_scale, 1e-4), -1, 1)
                qv = np.clip(Q / max(iq_scale, 1e-4), -1, 1)
                rgb = np.dstack([np.clip(yy + 1.14 * iv, 0, 1),
                                 np.clip(yy - 0.58 * iv - 0.39 * qv, 0, 1),
                                 np.clip(yy + 2.03 * qv, 0, 1)])
                img = (rgb * 255).astype(np.uint8)
                if a.snap and time.time() - last_print > 0.5:
                    last_print = time.time()
                    Image.fromarray(img).resize((640, 480), Image.LANCZOS).save(a.snap)
                    print('snap %s  warm rows %d  row %d  levels %.1f..%.1f' %
                          (a.snap, int(warm.any(axis=1).sum()), row % 300, ylo, yhi))
                if a.window:
                    from PIL import ImageTk
                    if win is None:
                        import tkinter as tk
                        root = tk.Tk(); root.title('wsdr analog (10 MS/s, colour)')
                        lab = tk.Label(root, bd=0, highlightthickness=0); lab.pack()
                        win = (root, lab)
                    root, lab = win
                    im = Image.fromarray(img).resize((640, 480), Image.BILINEAR)
                    ph = ImageTk.PhotoImage(im)
                    lab.configure(image=ph); lab.image = ph
                    root.update()
            else:
                time.sleep(0.002)
            if not a.window and a.seconds and time.time() - t0 > a.seconds:
                break
    except KeyboardInterrupt:
        pass
    finally:
        if proc:
            proc.send_signal(signal.SIGINT)
            try: proc.wait(timeout=2)
            except subprocess.TimeoutExpired: proc.kill()
        if win is not None:
            try: win[0].destroy()
            except Exception: pass


if __name__ == '__main__':
    main()
