#!/usr/bin/env python3
"""Merge and rank `iqprobe watch` results (one or more TSVs, e.g. widths 32/16/8).

For every address it shows the best evidence across files: fraction of passes
with a change, longest run of consecutive changing passes, toggled-bit count.
A sample tap (AR8030-style) changes on most passes while the receiver runs,
in long runs, with many bits (both bytes of a 16-bit I/Q pair) toggling.

Usage: iqwatch_analyze.py watch-w32-search.tsv watch-w16-search.tsv ... [--top N]
Pure stdlib, no device access.
"""
import sys


def load(path):
    meta, rows = {}, []
    width = None
    for ln in open(path):
        if ln.startswith("# iqprobe watch"):
            for kv in ln.split()[3:]:
                if "=" in kv:
                    k, v = kv.split("=", 1)
                    meta[k] = v
            width = int(meta.get("width", 32))
            continue
        if ln.startswith("#") or not ln.strip():
            continue
        f = ln.rstrip("\n").split("\t")
        if len(f) < 9:
            continue
        rows.append({
            "addr": int(f[0], 16), "width": width, "first": f[1], "min": f[2], "max": f[3],
            "changes": int(f[4]), "frac": float(f[5]), "maxrun": int(f[6]),
            "toggle": int(f[7], 16), "flag": f[8], "file": path,
        })
    return meta, rows


def main(argv):
    top = 25
    if "--top" in argv:
        i = argv.index("--top")
        top = int(argv[i + 1])
        argv = argv[:i] + argv[i + 2:]
    paths = argv[1:]
    if not paths:
        print(__doc__)
        return 2
    allrows = []
    for p in paths:
        meta, rows = load(p)
        print(f"{p}: width={meta.get('width')} secs={meta.get('secs')} passes={meta.get('passes')} "
              f"pass_us={meta.get('pass_us')} words={len(rows)}")
        allrows += rows
    taps = [r for r in allrows if r["flag"] == "TAP?"]
    print(f"\nTAP? candidates: {len(taps)}")
    for r in sorted(taps, key=lambda r: -r["frac"]):
        print(f"  0x{r['addr']:08x} w{r['width']:<2} frac={r['frac']:.4f} run={r['maxrun']} "
              f"bits={bin(r['toggle']).count('1')} tog={r['toggle']:08x}  {r['min']}..{r['max']}")
    print(f"\ntop {top} by change fraction (any flag):")
    for r in sorted(allrows, key=lambda r: (-r["frac"], -r["maxrun"]))[:top]:
        if r["changes"] == 0:
            break
        print(f"  0x{r['addr']:08x} w{r['width']:<2} frac={r['frac']:.4f} run={r['maxrun']:6d} "
              f"bits={bin(r['toggle']).count('1'):2d} tog={r['toggle']:08x} {r['flag']}")
    if not taps:
        print("\nNo TAP? at any width: no free-running sample register in this range "
              "while the receiver ran. If all three widths were covered, the 2 KiB "
              "baseband block is closed (see analysis/ar8030-kinship.md section 4).")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
