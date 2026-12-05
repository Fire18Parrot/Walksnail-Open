#!/usr/bin/env python3
"""Build a firmware-derived wordlist for the Artosyn/Walksnail root hash.

The hash is the fixed md5crypt `$1$ShTcuFXK$...` used by the 39.44.x goggles
and the 1S VTX. This script extracts printable strings from the extracted
firmware trees, the OTA images, the VTX userapp, U-Boot and the a7_rtos image,
then adds vendor/product/default terms and a small suffix list for a
combinator pass.

Usage:
  tools/make-vtx-wordlist.py [--out work/vtx-wordlist.txt]
                             [--suffixes work/vtx-suffixes.txt]
                             [path ...]

The generated files stay under work/ (gitignored). Nothing here talks to a
device.
"""
from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

DEFAULT_PATHS = [
    Path("/tmp/opencode/vtx_userapp"),
    ROOT / "work/fs/userapp",
    ROOT / "work/alpha_fs",
    ROOT / "work/old_fs",
    ROOT / "work/sky_extracted",
    ROOT / "work/gnd_extracted",
    ROOT / "work/alpha_extracted",
    ROOT / "work/old_extracted",
    ROOT / "work/sky394415",
    ROOT / "work/sky394418",
    ROOT / "work/uboot.bin",
    ROOT / "work/a7_rtos.bin",
    ROOT / "Avatar_Gnd_39.44.18.img",
    ROOT / "Avatar_Gnd_20.22.4.img",
    ROOT / "Avatar_Gnd_23.23.4.img",
    ROOT / "work/Avatar_Sky_39.44.15.img",
    ROOT / "work/Avatar_Sky_39.44.18.img",
]

TEXT_SUFFIXES = {
    ".sh", ".conf", ".json", ".txt", ".md", ".xml", ".ini", ".cfg", ".py",
    ".c", ".h", ".js", ".html", ".css", ".service", ".desktop", ".rules",
}

ASCII_RUN = re.compile(rb"[\x20-\x7e]{3,64}")
TOKEN = re.compile(r"[A-Za-z0-9_@!#$%^&*().+/-]{3,40}")
SPLIT = re.compile(r"[\s:;=,\\|'\"<>\[\]{}]+")

CURATED = """
root admin administrator password passwd pass secret letmein changeme default
factory service support update upgrade firmware ota recovery bootloader uboot
u-boot kernel initramfs rootfs userapp uiapp local factory userdata record
artosyn artisan ar9201 ar8211 ar8003 ar8003s ar8030 ar9311
sirius sirius9201 sirius-9201 sirius_9201
walksnail walksnailavatar walksnail_avatar walksnail-avatar walksnailfpv
walksnail2022 walksnail2023 walksnail2024 walksnail2025 walksnail2026
caddx caddxfpv caddx_avatar caddx-avatar caddxavatar
avatar avatarhd avatar_hd avatar-hd avatarsky avatar_sky avatar-sky
avatarfpv avatar_fpv avatar-fpv fatshark fatsharkavatar fatshark_avatar
fatsharkdominator dominator dominatorhd dominator_hd dominator-hd
goggles goggle vtx vrx fpv hdzero openipc rubyfpv kepyur analog ascent
sky skysky sky482 gnd gnd485 ground receiver transmitter airunit air_unit
lowdelay arcast arcastpro fpv_ldy fpv_grd fpv_sky fpv_sky_service bb_match
test_hid_service artosyn_upgrade ar_fpv_upgrade ar_fpv_service
sirius-clean-system-flag sirius_clean_system_flag
""".split()

SUFFIXES = (
    [str(y) for y in range(2017, 2027)]
    + ["!", "!!", "!!!", "@", "#", "123", "1234", "12345", "123456",
       "12345678", "0", "00", "01", "1", "01!", "123!", "1234!", "@123",
       "#123", "_2024", "_2025", "_2026", "2024!", "2025!", "2026!"]
)


def add_word(words: set[str], value: str) -> None:
    value = value.strip().strip("/._-")
    if not (3 <= len(value) <= 40):
        return
    if not any(c.isalnum() for c in value):
        return
    if value.startswith(("0x", "0X")) and len(value) > 10:
        return
    words.add(value)
    low = value.lower()
    if low != value:
        words.add(low)
    if low[:1].isalpha():
        words.add(low[:1].upper() + low[1:])


def feed_bytes(words: set[str], data: bytes) -> None:
    for run in ASCII_RUN.findall(data):
        try:
            text = run.decode("latin-1")
        except UnicodeDecodeError:
            continue
        add_word(words, text)
        for part in SPLIT.split(text):
            add_word(words, part)
        for part in TOKEN.findall(text):
            add_word(words, part)


def feed_text(words: set[str], text: str) -> None:
    for run in re.findall(r"[\x20-\x7e]{3,64}", text):
        add_word(words, run)
        for part in SPLIT.split(run):
            add_word(words, part)
        for part in TOKEN.findall(run):
            add_word(words, part)


def walk(words: set[str], path: Path) -> tuple[int, int]:
    files = 0
    if path.is_file():
        paths = [path]
    elif path.is_dir():
        paths = [p for p in path.rglob("*") if p.is_file()]
    else:
        return 0, 0
    for p in paths:
        try:
            if p.suffix.lower() in TEXT_SUFFIXES:
                feed_text(words, p.read_text(errors="ignore"))
            else:
                feed_bytes(words, p.read_bytes())
            files += 1
        except (OSError, MemoryError) as e:
            print(f"skip {p}: {e}", file=sys.stderr)
    return files, 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("paths", nargs="*", type=Path, help="files/dirs to scan")
    ap.add_argument("--out", type=Path, default=ROOT / "work/vtx-wordlist.txt")
    ap.add_argument("--suffixes", type=Path, default=ROOT / "work/vtx-suffixes.txt")
    args = ap.parse_args()

    paths = args.paths or DEFAULT_PATHS
    words: set[str] = set()
    total_files = 0
    for p in paths:
        if not p.exists():
            print(f"missing, skipped: {p}", file=sys.stderr)
            continue
        n, _ = walk(words, p)
        total_files += n
        print(f"scanned {p} ({n} files, {len(words)} words)", file=sys.stderr)

    for w in CURATED:
        add_word(words, w)

    args.out.parent.mkdir(parents=True, exist_ok=True)
    with args.out.open("w", encoding="utf-8") as f:
        for w in sorted(words):
            f.write(w + "\n")

    with args.suffixes.open("w", encoding="utf-8") as f:
        for s in SUFFIXES:
            f.write(s + "\n")

    print(f"files: {total_files}", file=sys.stderr)
    print(f"words: {len(words)} -> {args.out}", file=sys.stderr)
    print(f"suffixes: {len(SUFFIXES)} -> {args.suffixes}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
