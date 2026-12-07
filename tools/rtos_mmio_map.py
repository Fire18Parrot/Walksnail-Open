#!/usr/bin/env python3
"""List every MMIO block the a7_rtos baseband firmware references, and mark
the ones the device tree does not name.

    tools/rtos_mmio_map.py work/a7_rtos.bin work/dtb0.dtb [--base 0x8a000000]
                           [--below 0x80000000] [--min-refs 1] [--tsv out.tsv]

Sources of addresses (the RTOS is ARM, not Thumb; see analysis/receive-path.md):

  * movw/movt pairs into the same register within 12 instructions
    (full 32-bit constants; the low 16 bits give register offsets);
  * a lone movt (rX = imm << 16, low half 0): a block base, no offset;
  * literal-pool words: every 4-byte-aligned word in the image whose value
    falls in the address window. These include false positives (data that
    happens to look like an address), so they are counted separately.

Addresses are grouped per 4 KiB page. A page is "named" if it lies inside a
`reg` range of a device-tree node; the node path is printed.

Input files are untrusted firmware: sizes are bounds-checked and nothing is
executed.
"""
from __future__ import annotations

import argparse
import struct
import subprocess
import sys
from collections import defaultdict
from pathlib import Path

PAGE = 0x1000


def dtb_ranges(dtb: Path):
    """(start, end, path) for every reg entry, via dtc (no pylibfdt needed).

    Assumes #address-cells = #size-cells = 1, which holds for the AR9201 DTB.
    """
    try:
        dts = subprocess.run(["dtc", "-I", "dtb", "-O", "dts", str(dtb)],
                             capture_output=True, text=True, check=True).stdout
    except (OSError, subprocess.CalledProcessError) as e:
        sys.exit(f"dtc failed: {e}")
    ranges = []
    stack: list[str] = []
    for raw in dts.splitlines():
        line = raw.strip()
        if line.endswith("{"):
            name = line[:-1].strip()
            if ":" in name:  # label: node
                name = name.split(":", 1)[1].strip()
            stack.append(name)
        elif line.startswith("};"):
            if stack:
                stack.pop()
        elif line.startswith("reg = <") and stack:
            cells = line[len("reg = <"):].split(">")[0].split()
            try:
                vals = [int(c, 16) for c in cells]
            except ValueError:
                continue
            for i in range(0, len(vals) - 1, 2):
                if vals[i + 1]:
                    ranges.append((vals[i], vals[i] + vals[i + 1], "/".join(stack[1:])))
    return ranges


def named(addr, ranges):
    for s, e, p in ranges:
        if s <= addr < e:
            return p
    return None


def scan(blob: bytes, base: int, below: int, lo: int):
    n = len(blob) // 4
    words = struct.unpack_from(f"<{n}I", blob, 0)
    full = defaultdict(list)      # address -> [code va]
    movt_only = defaultdict(list)  # page base -> [code va]
    literal = defaultdict(int)    # address -> count
    last_movw: dict[int, tuple[int, int]] = {}
    for i, w in enumerate(words):
        cond = w >> 28
        if cond != 0xF:
            op = (w >> 20) & 0xFF
            if op in (0x30, 0x34):  # movw / movt (ARM, A1 encoding)
                rd = (w >> 12) & 0xF
                imm = ((w >> 4) & 0xF000) | (w & 0xFFF)
                if op == 0x30:
                    last_movw[rd] = (i, imm)
                else:
                    prev = last_movw.get(rd)
                    if prev and i - prev[0] <= 12:
                        a = imm << 16 | prev[1]
                        if lo <= a < below:
                            full[a].append((base + 4 * i, follow_offsets(words, i, rd)))
                    else:
                        a = imm << 16
                        if lo <= a < below:
                            movt_only[a].append((base + 4 * i, follow_offsets(words, i, rd)))
                    last_movw.pop(rd, None)
        if lo <= w < below and w & 3 == 0:
            literal[w] += 1
    return full, movt_only, literal


def follow_offsets(words, i, rd, window=24):
    """Register offsets used through base register `rd` after instruction i.

    Collects immediate offsets of ARM ldr/str (word/byte) and ldrh/strh/ldrd
    with Rn == rd, and follows one level of `add rX, rd, #imm`. Stops when rd
    is overwritten by a movw/movt/mov or the window ends. Approximate by design.
    """
    offs = set()
    bases = {rd: 0}
    for j in range(i + 1, min(i + 1 + window, len(words))):
        w = words[j]
        if w >> 28 == 0xF:
            continue
        rn = (w >> 16) & 0xF
        rt = (w >> 12) & 0xF
        top = (w >> 25) & 7
        if top == 0b010 and rn in bases:                       # ldr/str imm12
            imm = w & 0xFFF
            off = imm if (w >> 23) & 1 else -imm
            offs.add(bases[rn] + off)
        elif top == 0b000 and (w >> 22) & 1 and (w >> 7) & 1 and (w >> 4) & 1 \
                and (w >> 5) & 3 and rn in bases:               # ldrh/strh/ldrd imm8
            imm = ((w >> 4) & 0xF0) | (w & 0xF)
            off = imm if (w >> 23) & 1 else -imm
            offs.add(bases[rn] + off)
        elif top == 0b001 and (w >> 21) & 0xF == 0b0100 and rn in bases:  # add imm
            rot = ((w >> 8) & 0xF) * 2
            imm = w & 0xFF
            imm = ((imm >> rot) | (imm << (32 - rot))) & 0xFFFFFFFF if rot else imm
            if imm < 0x10000:
                bases[rt] = bases[rn] + imm
                continue
        # rd overwritten by a mov/movw/movt (data-processing with Rd field)
        if top == 0b001 and ((w >> 20) & 0xFF) in (0x30, 0x34, 0x3A, 0x3B) and rt in bases:
            bases.pop(rt)
            if not bases:
                break
        if top == 0b010 and (w >> 20) & 1 and rt in bases:  # ldr into the base reg
            bases.pop(rt)
            if not bases:
                break
    return {o for o in offs if 0 <= o < 0x10000}


def load_idents(path: Path):
    funcs = []
    if not path.exists():
        return funcs
    for line in path.read_text(errors="replace").splitlines():
        if line.startswith("#"):
            continue
        f = line.split("\t")
        try:
            funcs.append((int(f[0], 16), f[1]))
        except (ValueError, IndexError):
            continue
    funcs.sort()
    return funcs


def func_name(funcs, va, span=0x4000):
    import bisect
    i = bisect.bisect_right(funcs, (va, "\uffff")) - 1
    if i >= 0 and va - funcs[i][0] < span:
        return f"{funcs[i][1]}+{va - funcs[i][0]:#x}"
    return "?"


def detail(block, full, movt_only, funcs, ranges):
    lo, hi = block & ~0xFFFF, (block & ~0xFFFF) + 0x10000
    regs = defaultdict(set)   # absolute register -> functions
    nsites = 0
    for table in (full, movt_only):
        for addr, sites in table.items():
            if not lo <= addr < hi:
                continue
            for va, offs in sites:
                nsites += 1
                fn = func_name(funcs, va)
                targets = {addr + o for o in offs} or {addr}
                for t in targets:
                    regs[t].add(fn)
    node = named(lo, ranges)
    print(f"block 0x{lo:08x}-0x{hi - 1:08x}: {nsites} code sites, "
          f"{len(regs)} registers; DTB: {node or 'NOT IN DTB'}\n")
    for r in sorted(regs):
        fns = sorted(regs[r])
        more = f" (+{len(fns) - 4})" if len(fns) > 4 else ""
        print(f"  0x{r:08x}  {', '.join(fns[:4])}{more}")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("rtos", type=Path)
    ap.add_argument("dtb", type=Path)
    ap.add_argument("--base", type=lambda s: int(s, 0), default=0x8A000000)
    ap.add_argument("--above", type=lambda s: int(s, 0), default=0x01000000,
                    help="ignore addresses below this (default 0x01000000)")
    ap.add_argument("--below", type=lambda s: int(s, 0), default=0x80000000,
                    help="ignore addresses at or above this (DDR; default 0x80000000)")
    ap.add_argument("--min-refs", type=int, default=1,
                    help="hide pages with fewer code references")
    ap.add_argument("--tsv", type=Path, help="also write a per-page TSV")
    ap.add_argument("--block", type=lambda s: int(s, 0),
                    help="detail one 64 KiB block: every site, guessed function, offsets")
    ap.add_argument("--idents", type=Path, default=Path("analysis/a7_rtos-idents.tsv"),
                    help="function-name table for --block (approximate names)")
    a = ap.parse_args()

    blob = a.rtos.read_bytes()
    if len(blob) < 0x1000 or len(blob) > 64 << 20:
        sys.exit("unexpected RTOS size")
    ranges = dtb_ranges(a.dtb)
    full, movt_only, literal = scan(blob, a.base, a.below, a.above)

    pages = defaultdict(lambda: {"code": 0, "movt": 0, "lit": 0, "offs": set(), "sites": []})
    if a.block is not None:
        return detail(a.block, full, movt_only, load_idents(a.idents), ranges)

    for addr, sites in full.items():
        p = pages[addr & ~(PAGE - 1)]
        p["code"] += len(sites)
        p["offs"].add(addr & (PAGE - 1))
        for va, offs in sites:
            p["sites"].append(va)
            p["offs"].update((addr + o) & (PAGE - 1) for o in offs if (addr & (PAGE - 1)) + o < PAGE)
    for addr, sites in movt_only.items():
        p = pages[addr & ~(PAGE - 1)]
        p["movt"] += len(sites)
        for va, offs in sites:
            p["sites"].append(va)
            for o in offs:  # a movt base reaches pages above it through its offsets
                q = pages[(addr + o) & ~(PAGE - 1)] if o >= PAGE else p
                q["offs"].add((addr + o) & (PAGE - 1))
    for addr, cnt in literal.items():
        pages[addr & ~(PAGE - 1)]["lit"] += cnt

    rows = []
    for pg, p in sorted(pages.items()):
        refs = p["code"] + p["movt"]
        if refs < a.min_refs:
            continue
        rows.append((pg, refs, p, named(pg, ranges)))

    print(f"{len(rows)} pages with >= {a.min_refs} code reference(s) "
          f"in [{a.above:#x}, {a.below:#x})\n")
    print("page        code  movt   lit  dtb node / offsets")
    for pg, refs, p, node in rows:
        offs = sorted(p["offs"])
        o = " ".join(f"{x:03x}" for x in offs[:12]) + (" ..." if len(offs) > 12 else "")
        label = node if node else "** NOT IN DTB **"
        print(f"0x{pg:08x}  {p['code']:>4}  {p['movt']:>4}  {p['lit']:>4}  {label}")
        if o:
            print(f"{'':30}offs: {o}")

    unknown = [r for r in rows if not r[3]]
    print(f"\n{len(unknown)} page(s) referenced by code but not named in the DTB:")
    for pg, refs, p, _ in sorted(unknown, key=lambda r: -r[1]):
        sites = " ".join(f"{s:08x}" for s in sorted(p["sites"])[:6])
        print(f"  0x{pg:08x}  {refs} refs  e.g. {sites}")

    if a.tsv:
        with a.tsv.open("w") as f:
            f.write("page\tcode_refs\tmovt_only\tliteral_words\tdtb_node\toffsets\tsites\n")
            for pg, refs, p, node in rows:
                f.write(f"{pg:08x}\t{p['code']}\t{p['movt']}\t{p['lit']}\t{node or ''}\t"
                        f"{' '.join(f'{x:03x}' for x in sorted(p['offs']))}\t"
                        f"{' '.join(f'{s:08x}' for s in sorted(p['sites']))}\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
