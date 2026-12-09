#!/usr/bin/env python3
"""Analyze iqprobe spectrum TSV (RF energy sampler).

Reads the TSV produced by `iqprobe spectrum` (energy word 0x60680528 by
default; see analysis/rtos-iq-hunt.md). Prints an energy time-series summary,
flags any sweep-state register that varies (a candidate "current channel"
index), and — if one varies — bins mean energy by it to form a power-vs-state
spectrum. Energy is shown raw, as 10*log10, and as dBm using the RTOS's own
conversion (0x8a083788: dBm = 10*log10(bswap(E)) - 144, or -146 when the dB
value is <= 30; see analysis/ar8030-kinship.md).

LO words: state columns r_606800d0 .. r_606800f8 are AR8003 PLL words
(low byte N, upper 3 bytes the 24-bit fraction byte-swapped;
F = (N + frac/2^24) * 60 MHz for N > 84, * 30 MHz otherwise). They are decoded
to MHz, and a varying one is used to bin energy by frequency. Snapshot them with
  iqprobe spectrum --state 0x606800d0,0x606800d4,...,0x606800f8

Usage: iqspectrum_analyze.py SPECTRUM.tsv [--channel-col r_XXXXXXXX]

Pure stdlib; draws ASCII bars. No device access.
"""
import sys
import math


def load(path):
    rows, cols, meta = [], None, []
    with open(path) as f:
        for ln in f:
            ln = ln.rstrip("\n")
            if ln.startswith("#"):
                meta.append(ln)
                continue
            parts = ln.split("\t")
            if cols is None:
                cols = parts
                continue
            if len(parts) != len(cols):
                continue
            rows.append(parts)
    return meta, cols, rows


def col(cols, name):
    return cols.index(name) if name in cols else None


def db(x):
    return 10.0 * math.log10(x) if x > 0 else float("nan")


def dbm(x):
    d = db(x)
    return d - (144 if d > 30 else 146) if d == d else d


LO_REGS = {"r_%08x" % a for a in range(0x606800d0, 0x606800fc, 4)}


def lo_mhz(hexword):
    v = int(hexword, 16)
    n = v & 0xff
    frac = ((v >> 8) & 0xff) << 16 | ((v >> 16) & 0xff) << 8 | (v >> 24) & 0xff
    return (n + frac / 2 ** 24) * (60 if n > 84 else 30)


def bar(frac, width=40):
    n = max(0, min(width, int(round(frac * width))))
    return "#" * n + "." * (width - n)


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        sys.exit(2)
    path = sys.argv[1]
    chan_col = None
    if "--channel-col" in sys.argv:
        chan_col = sys.argv[sys.argv.index("--channel-col") + 1]

    meta, cols, rows = load(path)
    for m in meta:
        print(m)
    if not rows:
        print("no data rows")
        sys.exit(1)

    ci = {c: col(cols, c) for c in ("e_mean", "e_min", "e_max", "e_last", "n_upd", "n_rd", "t_ms")}
    emean = [int(r[ci["e_mean"]]) for r in rows]
    emax = [int(r[ci["e_max"]]) for r in rows]
    nupd = [int(r[ci["n_upd"]]) for r in rows]
    nrd = [int(r[ci["n_rd"]]) for r in rows]
    tms = [int(r[ci["t_ms"]]) for r in rows]

    span_s = (tms[-1] - tms[0]) / 1000.0 if len(tms) > 1 else 0.0
    tot_upd = sum(nupd)
    print(f"\nrows={len(rows)} span={span_s:.2f}s dwell~{span_s / max(len(rows),1)*1000:.0f}ms")
    print(f"energy update rate ~= {tot_upd / span_s:.0f} Hz" if span_s else "")
    lo, hi = min(emean), max(emean)
    print(f"e_mean: min={lo} ({dbm(lo):.1f} dBm) max={hi} ({dbm(hi):.1f} dBm), {db(hi) - db(lo):+.1f} dB span; peak e_max={max(emax)}")

    # state registers: which vary?
    state_cols = [c for c in cols if c.startswith("r_")]
    print("\nstate registers:")
    varying = []
    for c in state_cols:
        vals = [r[col(cols, c)] for r in rows]
        distinct = sorted(set(vals))
        tag = "VARIES" if len(distinct) > 1 else "static"
        if len(distinct) > 1:
            varying.append(c)
        ex = distinct[0] if len(distinct) == 1 else f"{len(distinct)} values e.g. {distinct[0]}..{distinct[-1]}"
        if c in LO_REGS:
            mhz = sorted({round(lo_mhz(v), 3) for v in distinct})
            ex += "  LO MHz: " + ", ".join(f"{m:.3f}" for m in mhz[:8]) + (" ..." if len(mhz) > 8 else "")
        print(f"  {c}: {tag}  {ex}")

    # choose a channel column
    if chan_col is None and varying:
        lo_vary = [c for c in varying if c in LO_REGS]
        chan_col = lo_vary[0] if lo_vary else varying[0]
    if chan_col and chan_col in cols:
        print(f"\npower-vs-state spectrum, binned by {chan_col}:")
        idx = col(cols, chan_col)
        agg = {}
        for r in rows:
            k = r[idx]
            if chan_col in LO_REGS:
                k = f"{lo_mhz(k):9.3f}MHz"
            e = int(r[ci["e_mean"]])
            a = agg.setdefault(k, [0, 0])
            a[0] += e
            a[1] += 1
        items = [(k, v[0] / v[1], v[1]) for k, v in agg.items()]
        items.sort(key=lambda x: x[0] if chan_col in LO_REGS else -x[1])
        gmax = max(x[1] for x in items) or 1
        for k, mean_e, cnt in items:
            print(f"  {k}  {dbm(mean_e):7.1f}dBm  n={cnt:4d}  {bar(mean_e / gmax)}")
    else:
        # time-series ASCII of e_mean (no channel context)
        print("\nenergy vs time (e_mean, relative):")
        gmax = hi or 1
        step = max(1, len(rows) // 40)
        for i in range(0, len(rows), step):
            print(f"  t={tms[i]:6d}ms {db(emean[i]):6.1f}dB {bar(emean[i] / gmax)}")

    # read-coverage caveat
    avg_rd = sum(nrd) / len(nrd)
    print(f"\n(avg {avg_rd:.0f} reads/dwell; update/read ratio {tot_upd/max(sum(nrd),1):.2f})")
    print("note: a varying state reg is a *candidate* channel index; confirm by")
    print("tuning the goggles to a known transmitter/channel. dBm uses the RTOS's")
    print("own -144/-146 offset (no per-unit calibration).")


if __name__ == "__main__":
    main()
