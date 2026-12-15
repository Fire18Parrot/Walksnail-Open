#!/usr/bin/env python3
"""wsdr_ref.py — live analog FPV reference monitor on the PC (RTL8812EU via wifi-sdr).

The dongle streams continuous 2.5 MS/s IQ from the VTX frequency; this script tails the
recorder file, FM-demodulates it, locks the line structure from the signal itself and shows
a 640x480 greyscale picture in a window. It is a bench reference for what the camera is
actually sending; it does not touch the goggles.

  python3 wsdr_ref.py                       # window, spawns the stream itself
  python3 wsdr_ref.py --snap /tmp/ref.png --seconds 6    # headless snapshot
  python3 wsdr_ref.py --no-spawn --file /tmp/wsdr_ref --window
"""
import argparse, os, signal, subprocess, sys, time
from collections import deque
import numpy as np
from PIL import Image

FL = 15734.264           # NTSC line rate
OUT_COLS = 640
FIELD_ROWS = 240
ROW0 = 22                # first active line after the vertical sync edge
ACT_START_US = 9.4       # active video starts after the sync edge
ACT_LEN_US = 52.6        # active line length


def fm_demod(iq):
    z = iq.astype(np.complex64)
    return -np.angle(z[1:] * np.conj(z[:-1])).astype(np.float32)


def lowpass(x, cut, fs, n=41):
    fc = cut / (fs / 2.0)
    k = np.arange(n) - n // 2
    h = np.sinc(fc * k) * np.hamming(n)
    h /= h.sum()
    return np.convolve(x, h, 'same')


class Raster:
    def __init__(self, fs):
        self.fs = fs
        self.T = fs / FL
        self.act0 = int(ACT_START_US * 1e-6 * fs)
        self.actw = max(int(ACT_LEN_US * 1e-6 * fs), 8)
        self.linelen = int(np.ceil(self.T)) + 1
        self.colpos = np.linspace(0, self.actw - 1, OUT_COLS)
        self.carry = np.zeros(0, np.float32)
        self.base = 0
        self.next_start = 0.0
        self.field = np.zeros((FIELD_ROWS, OUT_COLS), np.float32)
        self.fresh = False
        self.fields = 0
        self.lines = 0
        self.lo, self.hi = 0.0, 1.0
        self.row = 999
        self.prev_vsync = False
        self.last_relock = 0.0
        self.last_snap = 0.0
        self.hist = np.zeros(0, np.float32)
        self.hists = []
        self.hist_n = 0
        self.p_lo = deque(maxlen=24)
        self.p_hi = deque(maxlen=24)
        self.avg = 1

    def _relock(self, hist, hist_start):
        n = len(hist)
        if n < int(0.4 * self.fs):
            return
        ph = (np.arange(n) % self.T) / self.T
        b = (ph * 256).astype(np.int64) % 256
        acc = np.bincount(b, weights=hist, minlength=256)
        cnt = np.maximum(np.bincount(b, minlength=256), 1)
        prof = acc / cnt
        frac = float(np.argmin(prof)) / 256.0 * self.T
        d = (hist_start + frac - self.next_start + self.T / 2) % self.T - self.T / 2
        if abs(d) < self.T / 8:
            self.next_start += d

    def feed(self, comp, now):
        self.hists.append(comp)
        self.hist_n += len(comp)
        while self.hist_n - len(self.hists[0]) > int(0.6 * self.fs):
            self.hist_n -= len(self.hists[0])
            self.hists.pop(0)
        x = np.concatenate((self.carry, comp))
        abs0 = self.base
        nlines = int((len(x) + abs0 - self.next_start - self.act0 - self.actw - 2) // self.T)
        nlines = max(0, min(nlines, 4000))
        if nlines == 0:
            self.carry = x
            return

        starts = self.next_start + np.arange(nlines) * self.T
        idx = starts[:, None] + np.arange(self.linelen)[None, :] - abs0
        np.clip(idx, 0, len(x) - 1, out=idx)
        lines = x[idx.astype(np.int64)]

        p2 = float(np.percentile(lines, 2))
        p98 = float(np.percentile(lines, 98))
        thr = p2 + 0.28 * (p98 - p2)
        lowfrac = (lines < thr).mean(axis=1)

        cidx = (self.act0 + self.colpos)[None, :]
        cf = cidx.astype(np.int64).ravel()
        ax = lines[:, cf] * (1 - (cidx - cf)) + lines[:, cf + 1] * (cidx - cf)

        self.p_lo.append(float(np.percentile(ax, 2)))
        self.p_hi.append(float(np.percentile(ax, 98)))
        self.lo = float(np.median(self.p_lo))
        self.hi = float(np.median(self.p_hi))
        span = max(self.hi - self.lo, 1e-4)
        g = np.clip((ax - self.lo) / span, 0, 1).astype(np.float32)

        vsync = lowfrac > 0.60
        rows = np.full(nlines, -1, np.int32)
        r = self.row
        prev = self.prev_vsync
        done = 0
        for i in range(nlines):
            if vsync[i] and not prev and (r > 40 or r == 999):
                r = 0
                done += 1
            prev = bool(vsync[i])
            if ROW0 <= r < ROW0 + FIELD_ROWS:
                rows[i] = r - ROW0
            r += 1
        sel = rows >= 0
        if sel.any():
            gg = g[sel]
            if self.avg > 1:
                rr = rows[sel]
                self.field[rr, :] += (gg - self.field[rr, :]) / self.avg
            else:
                self.field[rows[sel], :] = gg
            self.lines += int(sel.sum())
        self.fields += done
        self.row = r
        self.prev_vsync = prev
        if done:
            self.fresh = True

        self.next_start = float(starts[-1] + self.T)
        used = int(np.ceil(self.next_start - abs0))
        self.carry = x[used:]
        self.base = abs0 + used
        if now - self.last_relock > 1.0:
            hist = np.concatenate(self.hists) if self.hists else self.hist
            self._relock(hist, abs0 + len(x) - len(hist))
            self.last_relock = now


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--channel', default='183')
    ap.add_argument('--rate', default='5', help='wifi-sdr rate selector (5 = 2.5 MS/s)')
    ap.add_argument('--file', default='/tmp/wsdr_ref')
    ap.add_argument('--cut', type=float, default=0.9e6, help='demod low-pass (Hz)')
    ap.add_argument('--snap', default=None)
    ap.add_argument('--no-spawn', action='store_true')
    ap.add_argument('--window', action='store_true')
    ap.add_argument('--seconds', type=float, default=0.0)
    ap.add_argument('--avg', type=int, default=1, help='temporal average over N fields (static scenes)')
    ap.add_argument('--loop', action='store_true', help='replay the recording in a loop (no dongle)')
    a = ap.parse_args()

    cs = a.file + '.cs16'
    fs = 2.5e6 if a.rate in ('5', '6') else 5e6
    proc = None
    if not a.no_spawn:
        for p in (cs, a.file + '.json'):
            try:
                os.unlink(p)
            except FileNotFoundError:
                pass
        cmd = ['./build/wsdr_cu', 'stream', '--pid', '0xa81a', '--channel', a.channel,
               '--rate', a.rate, '--seconds', '86400', '--path', 'a', '--out', a.file]
        proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for _ in range(300):
            if os.path.exists(cs):
                break
            time.sleep(0.1)

    ras = Raster(fs)
    ras.avg = max(1, a.avg)
    off = 0
    t0 = time.time()
    frames = 0
    last_print = 0.0
    win = None
    win_title = 'wsdr analog reference (dongle)'
    try:
        while True:
            sz = os.path.getsize(cs) if os.path.exists(cs) else 0
            if sz - off >= 1048576:
                with open(cs, 'rb') as f:
                    f.seek(off)
                    raw = f.read(min(sz - off, 2 << 20) & ~3)
                off += len(raw)
                if a.loop and off >= sz - 4:
                    off = 0
                iq = np.frombuffer(raw, dtype='<i2').astype(np.float32)
                comp = fm_demod(iq[0::2] + 1j * iq[1::2])
                comp = lowpass(comp, a.cut, fs)
                ras.feed(comp, time.time())
            if ras.fresh:
                ras.fresh = False
                frames += 1
                img = (ras.field * 255).astype(np.uint8)
                disp = np.repeat(img, 2, axis=0)
                if time.time() - last_print > 1.0:
                    last_print = time.time()
                    if a.snap:
                        import PIL.Image as I
                        I.fromarray(disp).save(a.snap)
                    print('%.1f fps, %.1f fields/s, %d lines/s, lo %.2f hi %.2f' %
                          (frames / max(time.time() - t0, 1e-3),
                           ras.fields / max(time.time() - t0, 1e-3),
                           ras.lines / max(time.time() - t0, 1e-3), ras.lo, ras.hi))
                if a.window:
                    from PIL import ImageTk
                    if win is None:
                        import tkinter as tk
                        root = tk.Tk()
                        root.title(win_title)
                        root.configure(bg='black')
                        label = tk.Label(root, bd=0, highlightthickness=0)
                        label.pack()
                        win = (root, label)
                    root, label = win
                    pil = Image.fromarray(disp)
                    ph = ImageTk.PhotoImage(pil)
                    label.configure(image=ph)
                    label.image = ph
                    root.update()
                    if not root.winfo_exists():
                        break
            else:
                time.sleep(0.004)
            if not a.window and a.seconds and time.time() - t0 > a.seconds:
                break
    except KeyboardInterrupt:
        pass
    finally:
        if proc:
            proc.send_signal(signal.SIGINT)
            try:
                proc.wait(timeout=2)
            except subprocess.TimeoutExpired:
                proc.kill()
        if a.window and win is not None:
            try:
                win[0].destroy()
            except Exception:
                pass
    print('done: %d frames, %d lines, %.1f fields/s' % (frames, ras.lines,
                                                       ras.fields / max(time.time() - t0, 1e-3)))


if __name__ == '__main__':
    main()
