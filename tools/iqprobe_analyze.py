#!/usr/bin/env python3
"""Analyse iqprobe output from the goggles.

    tools/iqprobe_analyze.py sweep   sweep.tsv
    tools/iqprobe_analyze.py capture capture.iqp [--spectrum out.csv]

`sweep` ranks the registers that changed during the read-only sweep by how
much they look like an I/Q sample tap: a tap changes between back-to-back
reads and toggles many bits in BOTH bytes of a 16-bit half (8-bit I in the low
byte, 8-bit Q in the high byte, as on the AR8030).

`capture` takes one tight-loop capture and asks whether the values behave like
complex baseband noise / signal rather than a counter, a status word or AGC:

  * many distinct values, few repeats between consecutive reads;
  * I and Q each roughly zero-mean (signed) with Gaussian-like kurtosis (~3)
    when no signal is present, and with similar spread;
  * I and Q weakly correlated with each other;
  * with a CW tone injected at a known offset, a clear spectral peak
    (needs numpy).

The input files come from a device and are treated as untrusted: every size
field is bounds-checked before use.
"""
from __future__ import annotations

import argparse
import math
import struct
import sys
from pathlib import Path

MAGIC = 0x42505149
HEADER = struct.Struct("<8I2Q")
STAMP = struct.Struct("<IIQ")
MAX_READS = 16 * 1024 * 1024


# ---------------------------------------------------------------- sweep
def popcount(v: int) -> int:
    return bin(v).count("1")


def sweep(path: Path) -> int:
    rows = []
    hangs = []
    for line in path.read_text(errors="replace").splitlines():
        if not line or line.startswith("#"):
            continue
        f = line.split("\t")
        if len(f) < 9:
            continue
        if f[1] == "HANG":
            hangs.append(f[0])
            continue
        try:
            addr = int(f[0], 16)
            distinct = int(f[4])
            toggle = int(f[5], 16)
            nspr = float(f[6])
        except ValueError:
            continue
        rows.append((addr, distinct, toggle, nspr, f[8], f[1]))

    if not rows:
        print("no result rows")
        return 1
    total = len(rows)
    nspr = sorted(r[3] for r in rows)
    print(f"{total} words read; median {nspr[total // 2]:.1f} ns/read "
          f"(~{1e3 / nspr[total // 2]:.2f} M reads/s from userspace)")
    if hangs:
        print(f"HANG (skipped, do not read again): {', '.join(hangs)}")

    changing = [r for r in rows if r[1] > 1]
    print(f"{len(changing)} words changed during their reads\n")
    if not changing:
        print("Nothing changed. Re-run with a VTX linked (receive chain active),\n"
              "and/or with a wider range (--from 0x60680000).")
        return 0

    def score(r):
        t = r[2]
        best = 0
        for half in (0, 16):
            lo = popcount((t >> half) & 0xFF)
            hi = popcount((t >> (half + 8)) & 0xFF)
            best = max(best, min(lo, hi))
        return best

    ranked = sorted(changing, key=lambda r: (score(r), r[1]), reverse=True)
    print("addr        flag  changes   toggle    I/Q-score  note")
    for r in ranked[:40]:
        s = score(r)
        note = "candidate tap: capture it" if s >= 5 and r[4] == "LIVE" else ""
        print(f"0x{r[0]:08x}  {r[4]:<4}  {r[1]:>8}  {r[2]:08x}  {s:>5}/8    {note}")
    print("\nI/Q-score = toggled bits in the weaker byte of the best 16-bit half.")
    print("Next: iqprobe capture <addr> --width 32 --n 4194304, then "
          "tools/iqprobe_analyze.py capture <file>")
    return 0


# ---------------------------------------------------------------- capture
def load_capture(path: Path):
    raw = path.read_bytes()
    if len(raw) < HEADER.size:
        raise SystemExit("file too short for a header")
    (magic, version, addr, width, n, n_stamps, cpu, flags,
     t0, t1) = HEADER.unpack_from(raw, 0)
    if magic != MAGIC or version != 1:
        raise SystemExit("not an iqprobe v1 capture")
    if width not in (8, 16, 32) or not 16 <= n <= MAX_READS:
        raise SystemExit("bad width or read count in header")
    bpr = width // 8
    need = HEADER.size + n * bpr + n_stamps * STAMP.size
    if n_stamps > n + 2 or len(raw) < need:
        raise SystemExit("file truncated or stamp count invalid")
    fmt = {8: "B", 16: "H", 32: "I"}[width]
    data = struct.unpack_from(f"<{n}{fmt}", raw, HEADER.size)
    off = HEADER.size + n * bpr
    stamps = [STAMP.unpack_from(raw, off + i * STAMP.size)[::2]
              for i in range(n_stamps)]
    return dict(addr=addr, width=width, n=n, cpu=cpu, rt=bool(flags & 1),
                t0=t0, t1=t1, data=data, stamps=stamps)


def s8(v: int) -> int:
    return v - 256 if v >= 128 else v


def moments(xs):
    n = len(xs)
    m = sum(xs) / n
    var = sum((x - m) ** 2 for x in xs) / n
    if var == 0:
        return m, 0.0, float("nan")
    k = sum((x - m) ** 4 for x in xs) / n / var ** 2
    return m, math.sqrt(var), k


def corr(a, b):
    n = len(a)
    ma, mb = sum(a) / n, sum(b) / n
    va = sum((x - ma) ** 2 for x in a)
    vb = sum((y - mb) ** 2 for y in b)
    if va == 0 or vb == 0:
        return float("nan")
    return sum((x - ma) * (y - mb) for x, y in zip(a, b)) / math.sqrt(va * vb)


STATS_MAX = 1 << 20  # pure-Python statistics are slow; use the first 1 Mi reads


def analyse_half(name, words, rate, spectrum_out):
    words = words[:STATS_MAX]
    n = len(words)
    distinct = len(set(words))
    repeats = sum(1 for i in range(1, n) if words[i] == words[i - 1]) / (n - 1)
    diffs = [(words[i] - words[i - 1]) & 0xFFFF for i in range(1, n)]
    steps = [d for d in diffs if d]  # ignore repeated reads of the same value
    small_up = sum(1 for d in steps if d < 64) / len(steps) if steps else 0.0
    i_ = [s8(w & 0xFF) for w in words]
    q_ = [s8(w >> 8) for w in words]
    mi, si, ki = moments(i_)
    mq, sq, kq = moments(q_)
    c_iq = corr(i_, q_)
    c_lag = corr(i_[:-1], i_[1:])

    print(f"\n[{name}] {distinct} distinct values, {repeats:.1%} repeats between reads")
    print(f"  I: mean {mi:+.2f} std {si:.2f} kurtosis {ki:.2f}")
    print(f"  Q: mean {mq:+.2f} std {sq:.2f} kurtosis {kq:.2f}")
    print(f"  corr(I,Q) {c_iq:+.3f}   lag-1 corr(I) {c_lag:+.3f}")

    verdict = []
    if distinct < 8:
        verdict.append("static or flag-like: not a tap")
    elif small_up > 0.9:
        verdict.append("monotonic small steps: a counter/timer, not a tap")
    else:
        ok = 0
        ok += distinct > 64
        ok += repeats < 0.6
        ok += 0 < si and 0 < sq and 0.5 < si / sq < 2.0
        ok += abs(mi) < 0.5 * max(si, 1) and abs(mq) < 0.5 * max(sq, 1)
        ok += not math.isnan(c_iq) and abs(c_iq) < 0.3
        ok += (2.0 < ki < 5.0) or (2.0 < kq < 5.0)
        verdict.append(f"I/Q-likeness {ok}/6"
                       + (" -> promising: repeat with a CW tone" if ok >= 5 else ""))
    print("  verdict: " + "; ".join(verdict))
    if distinct < 8:
        return

    try:
        import numpy as np
    except ImportError:
        print("  (numpy not installed: no spectrum)")
        return
    z = np.asarray(i_, dtype=np.float64) - mi + 1j * (np.asarray(q_, dtype=np.float64) - mq)
    nfft = 1 << min(16, max(8, int(math.log2(n)) - 4))
    segs = n // nfft
    win = np.hanning(nfft)
    psd = np.zeros(nfft)
    for s in range(segs):
        psd += np.abs(np.fft.fft(z[s * nfft:(s + 1) * nfft] * win)) ** 2
    psd = np.fft.fftshift(psd / max(segs, 1))
    freqs = np.fft.fftshift(np.fft.fftfreq(nfft, d=1.0 / rate))
    pk = int(np.argmax(psd))
    med = float(np.median(psd)) or 1e-30
    print(f"  spectrum (read rate {rate / 1e6:.2f} MHz, {segs} x {nfft}-pt): "
          f"peak {freqs[pk] / 1e3:+.1f} kHz, {10 * math.log10(max(psd[pk], 1e-30) / med):.1f} dB "
          "above median")
    if spectrum_out:
        out = Path(f"{spectrum_out}.{name}.csv") if name != "16" else Path(spectrum_out)
        with out.open("w") as f:
            f.write("freq_hz,psd_db\n")
            for fr, p in zip(freqs, psd):
                f.write(f"{fr:.1f},{10 * math.log10(p + 1e-30):.2f}\n")
        print(f"  spectrum -> {out}")


def capture(path: Path, spectrum_out: str | None) -> int:
    c = load_capture(path)
    secs = (c["t1"] - c["t0"]) / 1e9
    rate = c["n"] / secs if secs > 0 else 0.0
    print(f"0x{c['addr']:08x} {c['width']}-bit, {c['n']} reads on cpu {c['cpu']}"
          f"{' (SCHED_FIFO)' if c['rt'] else ''} in {secs:.3f} s = {rate / 1e6:.2f} M reads/s")

    st = c["stamps"]
    gaps = []
    for (i0, n0), (i1, n1) in zip(st, st[1:]):
        if i1 > i0:
            gaps.append(((n1 - n0) / (i1 - i0), i0))
    if gaps:
        per = sorted(g[0] for g in gaps)
        med = per[len(per) // 2]
        worst = max(gaps)
        slow = sum(1 for g in gaps if g[0] > 3 * med)
        print(f"timing: median {med:.1f} ns/read, worst block {worst[0]:.1f} ns/read at "
              f"read {worst[1]}, {slow}/{len(gaps)} blocks >3x median (preemption)")

    d = c["data"]
    if c["width"] == 32:
        analyse_half("lo16", [w & 0xFFFF for w in d], rate, spectrum_out)
        analyse_half("hi16", [w >> 16 for w in d], rate, spectrum_out)
    elif c["width"] == 16:
        analyse_half("16", list(d), rate, spectrum_out)
    else:
        print("8-bit capture: only value statistics")
        m, s, k = moments([s8(x) for x in d])
        print(f"  mean {m:+.2f} std {s:.2f} kurtosis {k:.2f}, {len(set(d))} distinct")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("sweep")
    p.add_argument("tsv", type=Path)
    p = sub.add_parser("capture")
    p.add_argument("iqp", type=Path)
    p.add_argument("--spectrum", help="write the averaged spectrum as CSV")
    a = ap.parse_args()
    if a.cmd == "sweep":
        return sweep(a.tsv)
    return capture(a.iqp, a.spectrum)


if __name__ == "__main__":
    sys.exit(main())
