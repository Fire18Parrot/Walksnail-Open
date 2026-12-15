#!/usr/bin/env python3
"""wsdr_ref7.py — live analog preview locked to vertical sync (RTL8822C/8812CU, 2.5 MS/s).

Vertical position comes from the VTX's own vsync (lines that are mostly blank), not from an
assumed frame length: this VTX's field is 263 lines with a second blanking group 12 lines
later, so cycling at 525/526 crept by a line per frame. The field starts at the first blanking
group; the second (equalizing pulses) is ignored. Horizontal: per-line sync tip within +-3.

  sudo python3 wsdr_ref7.py
  python3 wsdr_ref7.py --no-spawn --file CAP --snap out.png --seconds 3
"""
import argparse, os, signal, subprocess, sys, time
import numpy as np
from PIL import Image

FS = 2.5e6
T0 = FS / 15735.889      # measured from 20 MS/s LA banks (0.01 Hz); the VTX is 1.6 Hz high
FIELD = 263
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
        self.cols = int(T0)
        self.frame = np.zeros((FIELD, self.cols), np.float32)
        self.row = 0
        self.lines = 0
        self.have = False
        self.lo, self.hi = 0.0, 1.0
        self.prev_vs = False
        self.vsc = 0
        self.last_group = -10**9
        self.lock = 0
        self.ks = []
        self.ksub = []
        self.kbuf = []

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
            w0 = max(0, s - 3)
            win = self.buf[w0:w0 + 9]
            if len(win) < 9:
                break
            ki = int(np.argmin(win))
            sub = 0.0
            if 0 < ki < 8:
                y0, y1, y2 = win[ki - 1], win[ki], win[ki + 1]
                den = y0 - 2 * y1 + y2
                if den > 1e-9:
                    sub = 0.5 * (y0 - y2) / den
                    if abs(sub) > 0.5: sub = 0.0
            k = ki - 3
            self.ks.append(k)
            self.ksub.append(sub)
            s += k
            self.kbuf.append(k)
            if len(self.kbuf) >= 2000:
                mk = float(np.mean(self.kbuf))
                if mk > 0.3: self.T += 0.002          # sync drifting late: lengthen the period
                elif mk < -0.3: self.T -= 0.002
                self.kbuf = []
            seg = self.buf[s:s + self.cols]
            if len(seg) < self.cols:
                break
            lo = float(seg.min()); hi = float(seg.max())
            lf = float((seg < lo + 0.45 * (hi - lo + 1e-9)).mean())
            vs = lf > 0.85
            if vs and not self.prev_vs:
                # a blanking group starts; the field begins at the first one, not the
                # equalizing group 12 lines later
                if self.lines - self.last_group > 100:
                    self.row = 0
                    self.lock += 1
                self.last_group = self.lines
            if vs:
                self.vsc += 1
            else:
                if self.vsc >= 2 and self.lines - self.last_group > 100:
                    self.row = 0; self.lock += 1; self.last_group = self.lines
                self.vsc = 0
            self.prev_vs = vs
            if not (vs and lf > 0.95):
                self.frame[self.row % FIELD] = seg
                self.row = (self.row + 1) % FIELD
            self.lines += 1
            self.next_start = float(s + self.base + self.T)
        used = int(self.next_start) - self.base - guard
        if used > 0:
            self.buf = self.buf[used:]
            self.base += used

    def image(self):
        if self.lock < 3:
            return None
        # active raster only: drop the horizontal blanking (sync + back porch) and the
        # vertical blanking lines after the field start, so the picture fills the display
        a0 = int(9.4e-6 * FS); aw = int(52.6e-6 * FS)
        Y = self.frame[22:22 + 240, a0:a0 + aw]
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
        return np.asarray(im)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--file', default='/tmp/wsdr_ref7')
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
            if time.time() - last > 0.033:
                last = time.time()
                img = ras.image()
                if img is not None:
                    if a.snap:
                        Image.fromarray(img).save(a.snap)
                        print('lock %d lines %d' % (ras.lock, ras.lines))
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