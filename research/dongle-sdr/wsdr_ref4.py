#!/usr/bin/env python3
"""wsdr_ref4.py — analog preview (2.5 MS/s, colour, stable) for RTL8822C/8812CU.

Proven recipe: fold the stream at the line rate once to get the sync phase and the exact
period, then extract lines at a fixed cadence and stack consecutive lines. No per-line PLL
and no vsync logic (those scrambled the picture). Colour from the 1.0795 MHz alias.

  sudo python3 wsdr_ref4.py                # live window (needs root: the card is unbound from rtw88)
  python3 wsdr_ref4.py --no-spawn --file CAP --snap out.png --seconds 3
"""
import argparse, os, signal, subprocess, sys, time
import numpy as np
from PIL import Image

FS = 2.5e6
T0 = FS / 15734.264
FSC = 3.579545e6
FAL = abs(FSC - round(FSC / FS) * FS)      # 1.0795 MHz
ACT0 = int(9.4e-6 * FS)
ACTW = int(52.6e-6 * FS)
OUT_W = 640
ROWS = 262
OUT_H = 480


def demod(iq):
    z = iq.astype(np.complex64)
    return -np.angle(z[1:] * np.conj(z[:-1])).astype(np.float32)


def fir(cut, n):
    k = np.arange(n) - n // 2
    h = np.sinc((cut / (FS / 2)) * k) * np.hamming(n)
    return (h / h.sum()).astype(np.float32)


class Raster:
    def __init__(self):
        self.T = T0
        self.next_start = None
        self.buf = np.zeros(0, np.float32)
        self.fb = np.zeros(0, np.float32)
        self.base = 0
        self.frame = np.zeros((ROWS, OUT_W, 3), np.float32)
        self.row = 0
        self.lines = 0
        self.hlp = fir(0.60e6, 51)
        self.hq = fir(0.34e6, 21)
        self.have_lvl = False
        self.lo, self.hi = 0.0, 1.0
        self.ci, self.cq = 0.0, 0.0

    def _acquire(self):
        if len(self.buf) < int(0.45 * FS):
            return False
        x = self.buf[:int(0.5 * FS)].copy()
        x -= x.mean()
        # period from the autocorrelation near T0
        ac = np.correlate(x[:int(0.2 * FS)], x[:int(0.2 * FS)], 'full')[int(0.2 * FS) - 1:]
        lo, hi = int(T0 * 0.9), int(T0 * 1.12)
        k = lo + int(np.argmax(ac[lo:hi]))
        if abs(k - T0) < 4:
            self.T = float(k)
        ph = (np.arange(len(x)) % self.T) / self.T
        b = (ph * 256).astype(np.int64) % 256
        P = np.bincount(b, weights=x, minlength=256) / np.maximum(np.bincount(b, minlength=256), 1)
        self.next_start = self.base + float(np.argmin(P)) / 256.0 * self.T
        return True

    def feed(self, comp):
        # luma: filter the stream (as the proven recipe did); keep the raw for chroma
        self.buf = np.concatenate((self.buf, np.convolve(comp, self.hlp, 'same')))
        self.fb = np.concatenate((self.fb, comp))
        if self.next_start is None and not self._acquire():
            return
        guard = ACT0 + ACTW + 2
        while self.next_start + guard < self.base + len(self.buf):
            s = int(round(self.next_start)) - self.base
            seg = self.buf[s:s + int(self.T) + 1]
            segc = self.fb[s:s + int(self.T) + 1]
            if len(seg) < ACT0 + ACTW:
                break
            self._line(seg, segc)
            self.next_start += self.T
            self.lines += 1
        used = int(self.next_start) - self.base - guard
        if used > 0:
            self.buf = self.buf[used:]
            self.fb = self.fb[used:]
            self.base += used

    def _line(self, seg, segc):
        act = seg[ACT0:ACT0 + ACTW].astype(np.float32)
        y = act
        actc = segc[ACT0:ACT0 + ACTW].astype(np.float32)
        b0, b1 = int(4.7e-6 * FS), min(int(9.2e-6 * FS), len(segc) - 1)
        burst = segc[b0:b1]
        tt = np.arange(len(burst)) / FS
        bz = (burst * np.exp(-2j * np.pi * FAL * tt)).mean() if len(burst) > 2 else 1 + 0j
        ph = np.angle(bz) if abs(bz) > 1e-6 else 0.0
        tn = np.arange(ACTW) / FS
        ch = actc * np.exp(-2j * np.pi * FAL * tn - 1j * ph)
        i_ = np.convolve(ch.real.astype(np.float32), self.hq, 'same')
        q_ = np.convolve(ch.imag.astype(np.float32), self.hq, 'same')
        idx = np.linspace(0, ACTW - 1, OUT_W)
        xi = np.arange(ACTW)
        r = self.row % ROWS
        self.frame[r, :, 0] = np.interp(idx, xi, y)
        self.frame[r, :, 1] = np.interp(idx, xi, i_)
        self.frame[r, :, 2] = np.interp(idx, xi, q_)
        self.row = (r + 1) % ROWS

    def image(self):
        Y = self.frame[:, :, 0]
        p1, p99 = np.percentile(Y, [1, 99.5])
        if p99 - p1 < 1e-4:
            return None
        if not self.have_lvl:
            self.lo, self.hi = p1, p99; self.have_lvl = True
        else:
            self.lo = 0.7 * self.lo + 0.3 * p1
            self.hi = 0.7 * self.hi + 0.3 * p99
        span = max(self.hi - self.lo, 1e-4)
        y = np.clip((Y - self.lo) / span, 0, 1)
        cs = 0.5 * 0.40 * span
        iv = np.clip(self.frame[:, :, 1] / max(cs, 1e-5), -1, 1)
        qv = np.clip(self.frame[:, :, 2] / max(cs, 1e-5), -1, 1)
        rgb = np.dstack([np.clip(y + 1.14 * iv, 0, 1),
                         np.clip(y - 0.58 * iv - 0.39 * qv, 0, 1),
                         np.clip(y + 2.03 * qv, 0, 1)])
        return (rgb * 255).astype(np.uint8)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--file', default='/tmp/wsdr_ref4')
    ap.add_argument('--channel', default='183')
    ap.add_argument('--rate', default='5')
    ap.add_argument('--pid', default='0xc82c')
    ap.add_argument('--snap', default=None)
    ap.add_argument('--no-spawn', action='store_true')
    ap.add_argument('--window', action='store_true')
    ap.add_argument('--mono', action='store_true')
    ap.add_argument('--seconds', type=float, default=0.0)
    a = ap.parse_args()
    cs = a.file + '.cs16'
    proc = None
    if not a.no_spawn:
        for p in (cs, a.file + '.json'):
            try: os.unlink(p)
            except FileNotFoundError: pass
        cmd = ['build/wsdr_cu', 'stream', '--pid', a.pid, '--channel', a.channel,
               '--rate', a.rate, '--seconds', '86400', '--path', 'a', '--out', a.file]
        proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for _ in range(300):
            if os.path.exists(cs): break
            time.sleep(0.1)
    ras = Raster()
    off = 0
    t0 = time.time()
    last = 0.0
    win = None
    try:
        while True:
            sz = os.path.getsize(cs) if os.path.exists(cs) else 0
            if sz - off >= 262144:
                with open(cs, 'rb') as f:
                    f.seek(off)
                    raw = f.read(min(sz - off, 1 << 20) & ~3)
                off += len(raw)
                iq = np.frombuffer(raw, dtype='<i2').astype(np.float32)
                ras.feed(demod(iq[0::2] + 1j * iq[1::2]))
            if ras.lines and time.time() - last > 0.033:
                last = time.time()
                img = ras.image()
                if img is not None:
                    disp = np.repeat(img, 2, axis=0)[:OUT_H]
                    if a.mono:
                        disp = np.dstack([disp[:, :, 0]] * 3)
                    if a.snap:
                        Image.fromarray(disp).save(a.snap)
                    if a.window:
                        from PIL import ImageTk
                        if win is None:
                            import tkinter as tk
                            root = tk.Tk(); root.title('analog 2.5 MS/s')
                            lab = tk.Label(root, bd=0, highlightthickness=0); lab.pack()
                            win = (root, lab)
                        root, lab = win
                        im = Image.fromarray(disp).resize((640, OUT_H), Image.BILINEAR)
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