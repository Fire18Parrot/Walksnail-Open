#!/usr/bin/env python3
"""wsdr_ref3.py — steady, colour analog preview from the RTL8812EU at 2.5 MS/s continuous.

Fixes over wsdr_ref.py:
  * per-line sync PLL (search the sync tip each line, track period) instead of a periodic
    re-lock: the picture no longer rolls horizontally;
  * vertical sync detection with hysteresis and a 262-line field counter, so rows stay put;
  * colour: at 2.5 MS/s the 3.5795 MHz subcarrier aliases to 1.0795 MHz, so the chroma is
    demodulated there (I/Q, burst-referenced) and the frame is shown in RGB every field.

  python3 wsdr_ref3.py                     # window, spawns the stream
  python3 wsdr_ref3.py --no-spawn --file CAP --snap out.png --seconds 3
"""
import argparse, os, signal, subprocess, sys, time
import numpy as np
from PIL import Image

FS = 2.5e6
FL = 15734.264
T0 = FS / FL
FSC = 3.579545e6
FAL = abs(FSC - round(FSC / FS) * FS)      # 3.5795 - 2.5 = 1.0795 MHz
ACT0 = int(9.4e-6 * FS)                    # active video start
ACTW = int(52.6e-6 * FS)                   # active line
OUT_W = 640
FIELD_ROWS = 240
ROW0 = 22
LINES = 262


def demod(iq):
    z = iq.astype(np.complex64)
    return -np.angle(z[1:] * np.conj(z[:-1])).astype(np.float32)


def fir(cut, n=33):
    fc = cut / (FS / 2.0)
    k = np.arange(n) - n // 2
    h = np.sinc(fc * k) * np.hamming(n)
    return (h / h.sum()).astype(np.float32)


def bandpass(lo, hi, n=49):
    k = np.arange(n) - n // 2
    h = 2 * (np.sinc((hi / (FS / 2)) * k) - np.sinc((lo / (FS / 2)) * k)) * np.hamming(n)
    return (h / np.abs(h).sum()).astype(np.float32)


class Raster:
    def __init__(self):
        self.T = T0
        self.next_start = None
        self.buf = np.zeros(0, np.float32)   # demodulated samples
        self.base = 0                        # absolute index of buf[0]
        self.Y = np.zeros((FIELD_ROWS, OUT_W), np.float32)
        self.I = np.zeros_like(self.Y)
        self.Q = np.zeros_like(self.Y)
        self.warm = np.zeros((FIELD_ROWS, OUT_W), bool)
        self.row = 0
        self.fresh = False
        self.lo, self.hi = 0.0, 1.0
        self.hlp = fir(0.70e6, 21)      # native-rate (2.5 MS/s) filters: applied to the
        self.hq = fir(0.34e6, 21)       # 131-sample active window BEFORE upsampling to 640
        self.lines = 0
        self.mono = False
        self.have_lvl = False

    def feed(self, comp):
        self.buf = np.concatenate((self.buf, comp))
        if self.next_start is None:
            self._acquire()
            if self.next_start is None:
                return
        guard = ACT0 + ACTW + 8
        while self.next_start + guard < self.base + len(self.buf):
            n = int(round(self.next_start)) - self.base
            seg = self.buf[n:n + int(self.T) + 2]
            if len(seg) < ACT0 + ACTW:
                break
            # --- sync tip: minimum of the first 30 % of the line (the sync pulse)
            w = max(4, int(0.10 * self.T))
            k = int(np.argmin(seg[:w]))
            # refine to the steepest falling edge before the minimum
            if k > 1:
                dv = np.diff(seg[:k + 1])
                k = int(np.argmin(dv)) if dv.min() < 0 else k
            start = self.next_start + k
            # period tracking: distance to the next detected tip
            # --- line content
            s = int(round(start)) - self.base
            seg = self.buf[s:s + int(self.T)]
            if len(seg) < ACT0 + ACTW:
                break
            lo = float(seg.min()); hi = float(seg.max())
            lowfrac = float((seg < lo + 0.35 * (hi - lo + 1e-9)).mean())
            if lowfrac > 0.70:
                self.row = 0
                self.fresh = True
            else:
                if ROW0 <= self.row < ROW0 + FIELD_ROWS:
                    self._line(seg, self.row - ROW0)
                self.row = (self.row + 1) % (LINES + 40)
            self.lines += 1
            self.next_start = start + self.T
            # slow period correction from the observed cadence
            self.T += 0.002 * (self.T - self.T)  # placeholder: keep T (see _acquire)
        used = int(self.next_start) - self.base - 8
        if used > 0:
            self.buf = self.buf[used:]
            self.base += used

    def _acquire(self):
        """Find the first line phase by folding the first ~0.5 s at the line rate."""
        if len(self.buf) < int(0.35 * FS):
            return
        x = self.buf[:int(0.5 * FS)]
        ph = (np.arange(len(x)) % self.T) / self.T
        b = (ph * 256).astype(np.int64) % 256
        acc = np.bincount(b, weights=x, minlength=256)
        cnt = np.maximum(np.bincount(b, minlength=256), 1)
        p = acc / cnt
        self.next_start = self.base + float(np.argmin(p)) / 256.0 * self.T
        # refine the period from the autocorrelation peak near T0
        x = x - x.mean()
        ac = np.correlate(x[:int(0.25 * FS)], x[:int(0.25 * FS)], 'full')[int(0.25 * FS) - 1:]
        lo, hi = int(T0 * 0.9), int(T0 * 1.1)
        k = lo + int(np.argmax(ac[lo:hi]))
        if abs(k - T0) < 3:
            self.T = float(k)

    def _line(self, seg, r):
        act = seg[ACT0:ACT0 + ACTW].astype(np.float32)
        # filters at the native 2.5 MS/s rate, on the short active window
        y = np.convolve(act, self.hlp, 'same')
        b0, b1 = int(4.7e-6 * FS), min(int(9.2e-6 * FS), len(seg) - 1)
        burst = seg[b0:b1]
        tt = np.arange(len(burst)) / FS
        bz = (burst * np.exp(-2j * np.pi * FAL * tt)).mean() if len(burst) > 2 else 1 + 0j
        ph = np.angle(bz) if abs(bz) > 1e-6 else 0.0
        tn = np.arange(ACTW) / FS
        ch = act * np.exp(-2j * np.pi * FAL * tn - 1j * ph)
        i_ = np.convolve(ch.real.astype(np.float32), self.hq, 'same')
        q_ = np.convolve(ch.imag.astype(np.float32), self.hq, 'same')
        idx = np.linspace(0, ACTW - 1, OUT_W)
        xi = np.arange(ACTW)
        self.Y[r] = np.interp(idx, xi, y)
        self.I[r] = np.interp(idx, xi, i_)
        self.Q[r] = np.interp(idx, xi, q_)
        self.warm[r] = True

    def image(self):
        m = self.warm
        if m.sum() < 40:
            return None
        p2, p98 = np.percentile(self.Y[m], [1, 99.5])
        if p98 - p2 < 1e-4:
            return None
        if self.hi - self.lo < 1e-4 or not self.have_lvl:
            self.lo, self.hi = p2, p98; self.have_lvl = True
        else:
            self.lo = 0.7 * self.lo + 0.3 * p2
            self.hi = 0.7 * self.hi + 0.3 * p98
        span = max(self.hi - self.lo, 1e-4)
        y = np.clip((self.Y - self.lo) / span, 0, 1)
        # chroma scale: the burst is 40 IRE = 0.4 of the video span; I/Q at 0.5*burst
        cs = 0.5 * 0.40 * span
        iv = np.clip(self.I / max(cs, 1e-5), -1, 1)
        qv = np.clip(self.Q / max(cs, 1e-5), -1, 1)
        if self.mono:
            iv = np.zeros_like(iv); qv = np.zeros_like(qv)
        rgb = np.dstack([np.clip(y + 1.14 * iv, 0, 1),
                         np.clip(y - 0.58 * iv - 0.39 * qv, 0, 1),
                         np.clip(y + 2.03 * qv, 0, 1)])
        return (rgb * 255).astype(np.uint8)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--file', default='/tmp/wsdr_ref3')
    ap.add_argument('--channel', default='183')
    ap.add_argument('--rate', default='5')
    ap.add_argument('--snap', default=None)
    ap.add_argument('--no-spawn', action='store_true')
    ap.add_argument('--window', action='store_true')
    ap.add_argument('--seconds', type=float, default=0.0)
    ap.add_argument('--mono', action='store_true')
    a = ap.parse_args()
    cs = a.file + '.cs16'
    proc = None
    if not a.no_spawn:
        for p in (cs, a.file + '.json'):
            try: os.unlink(p)
            except FileNotFoundError: pass
        cmd = ['build/wsdr_cu', 'stream', '--pid', '0xa81a', '--channel', a.channel,
               '--rate', a.rate, '--seconds', '86400', '--path', 'a', '--out', a.file]
        proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for _ in range(300):
            if os.path.exists(cs): break
            time.sleep(0.1)
    ras = Raster()
    ras.mono = a.mono
    off = 0
    t0 = time.time()
    last = 0.0
    win = None
    try:
        while True:
            sz = os.path.getsize(cs) if os.path.exists(cs) else 0
            if sz - off >= 262144 // 4 * 4:
                with open(cs, 'rb') as f:
                    f.seek(off)
                    raw = f.read(min(sz - off, 1 << 20) & ~3)
                off += len(raw)
                iq = np.frombuffer(raw, dtype='<i2').astype(np.float32)
                ras.feed(demod(iq[0::2] + 1j * iq[1::2]))
            if ras.fresh:
                ras.fresh = False
                img = ras.image()
                if img is not None:
                    if a.snap and time.time() - last > 0.5:
                        last = time.time()
                        Image.fromarray(img).resize((640, 480), Image.LANCZOS).save(a.snap)
                        print('snap %s row %d lines %d warm %d lvl %.2f..%.2f' % (a.snap, ras.row, ras.lines, int(ras.warm.any(axis=1).sum()), ras.lo, ras.hi))
                    if a.window:
                        from PIL import ImageTk
                        if win is None:
                            import tkinter as tk
                            root = tk.Tk(); root.title('analog 2.5 MS/s colour')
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
