#!/usr/bin/env python3
"""wsdr_ref5.py — live analog preview (stable, mono) for RTL8822C/8812CU at 2.5 MS/s.

Mirrors the proven still recipe: demodulate, low-pass the stream at 0.6 MHz, fold once for
the sync phase and the exact line period, extract consecutive lines into a native 158x262
frame, then upscale once (Lanczos) for display. That is the combination that produced a
clean picture; per-line resampling and PLL/vsync attempts made it worse.

  sudo python3 wsdr_ref5.py                 # live window (card must be unbound from rtw88)
  python3 wsdr_ref5.py --no-spawn --file CAP --snap out.png --seconds 3
"""
import argparse, os, signal, subprocess, sys, time
import numpy as np
from PIL import Image

FS = 2.5e6
T0 = FS / 15734.264
ROWS = 525
DISP = (640, 480)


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
        self.base = 0
        self.lp = fir(0.60e6, 51)
        self.frame = np.zeros((ROWS, int(T0)), np.float32)
        self.row = 0
        self.cols = int(T0)
        self.lines = 0
        self.have = False
        self.lo, self.hi = 0.0, 1.0
        self.ks = []

    def _acquire(self):
        if len(self.buf) < int(0.45 * FS):
            return False
        x = self.buf[:int(0.5 * FS)]
        ph = (np.arange(len(x)) % self.T) / self.T
        b = (ph * 256).astype(np.int64) % 256
        P = np.bincount(b, weights=x, minlength=256) / np.maximum(np.bincount(b, minlength=256), 1)
        self.next_start = self.base + float(np.argmin(P)) / 256.0 * self.T
        return True

    def feed(self, comp):
        self.buf = np.concatenate((self.buf, np.convolve(comp, self.lp, 'same')))
        if self.next_start is None and not self._acquire():
            return
        guard = self.cols + 2
        while self.next_start + guard < self.base + len(self.buf):
            s = int(round(self.next_start)) - self.base
            # tight sync lock: the tip is the minimum of the first few samples; +-3 window
            w0 = max(0, s - 3)
            win = self.buf[w0:w0 + 9]
            if len(win) < 9:
                break
            k = int(np.argmin(win)) - 3
            self.ks.append(k)
            s += k
            seg = self.buf[s:s + self.cols]
            if len(seg) < self.cols:
                break
            self.frame[self.row % ROWS] = seg
            self.row = (self.row + 1) % ROWS
            self.lines += 1
            self.next_start = float(s + self.base + self.T)
        used = int(self.next_start) - self.base - guard
        if used > 0:
            self.buf = self.buf[used:]
            self.base += used

    def image(self):
        if self.lines < ROWS:
            return None
        Y = self.frame[:262]      # one field of the locked 525-line frame
        p1, p99 = np.percentile(Y, [1, 99.5])
        if p99 - p1 < 1e-4:
            return None
        if not self.have:
            self.lo, self.hi = p1, p99; self.have = True
        else:
            self.lo = 0.7 * self.lo + 0.3 * p1
            self.hi = 0.7 * self.hi + 0.3 * p99
        y = np.clip((Y - self.lo) / max(self.hi - self.lo, 1e-4), 0, 1)
        im = Image.fromarray((y * 255).astype(np.uint8)).resize(DISP, Image.LANCZOS)
        return np.asarray(im), (np.bincount(np.array(self.ks) + 3, minlength=9) if self.ks else None)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--file', default='/tmp/wsdr_ref5')
    ap.add_argument('--channel', default='183')
    ap.add_argument('--rate', default='5')
    ap.add_argument('--pid', default='0xc82c')
    ap.add_argument('--snap', default=None)
    ap.add_argument('--no-spawn', action='store_true')
    ap.add_argument('--window', action='store_true')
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
    ref = None
    last_check = 0.0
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
            if ras.lines and time.time() - last_check > 2.0 and ras.lines > 600:
                last_check = time.time()
                f = ras.frame[:262].copy()
                if ref is None:
                    ref = f
                    print('drift: reference taken')
                else:
                    A = np.fft.fft2(f - f.mean()); B = np.fft.fft2(ref - ref.mean())
                    R = A * np.conj(B); R /= np.abs(R) + 1e-9
                    c = np.fft.ifft2(R).real
                    dy, dx = np.unravel_index(np.argmax(c), c.shape)
                    if dy > 131: dy -= 262
                    if dx > 79: dx -= 158
                    print('drift: dx %+d dy %+d samples/rows vs reference' % (dx, dy))
            if ras.lines and time.time() - last > 0.033:
                last = time.time()
                res = ras.image()
                if res is not None:
                    img, kh = res
                    if a.snap:
                        Image.fromarray(img).save(a.snap)
                        if kh is not None:
                            print('sync-lock histogram (offset -3..+3):', kh.tolist())
                    if a.window:
                        from PIL import ImageTk
                        if win is None:
                            import tkinter as tk
                            root = tk.Tk(); root.title('analog 2.5 MS/s')
                            lab = tk.Label(root, bd=0, highlightthickness=0); lab.pack()
                            win = (root, lab)
                        root, lab = win
                        ph = ImageTk.PhotoImage(Image.fromarray(img))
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