#!/usr/bin/env python3
"""Wrap a raw ARM kernel image as a U-Boot legacy uImage.

QEMU's arm boot loads `-kernel` via load_uimage_as() and honours the uImage
load address, so this is how we place a raw (already-decompressed) kernel at
its link address (0x80008000 for the AR9201 kernels).

Usage: tools/mkuimage.py IN OUT [--load 0x80008000] [--entry 0x80008000]
                             [--os 5] [--arch 2] [--type 2] [--comp 0]
                             [--name Sirius] [--trim]
"""
import argparse
import struct
import time
import zlib

MAGIC = 0x27051956


def crc32(data: bytes) -> int:
    return zlib.crc32(data) & 0xFFFFFFFF


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("src")
    ap.add_argument("dst")
    ap.add_argument("--load", type=lambda x: int(x, 0), default=0x80008000)
    ap.add_argument("--entry", type=lambda x: int(x, 0), default=0x80008000)
    ap.add_argument("--os", type=int, default=5)      # IH_OS_LINUX
    ap.add_argument("--arch", type=int, default=2)    # IH_ARCH_ARM
    ap.add_argument("--type", type=int, default=2)    # IH_TYPE_KERNEL
    ap.add_argument("--comp", type=int, default=0)    # IH_COMP_NONE
    ap.add_argument("--name", default="Sirius")
    ap.add_argument("--trim", action="store_true",
                    help="drop trailing zero padding before wrapping")
    args = ap.parse_args()

    data = open(args.src, "rb").read()
    if args.trim:
        data = data.rstrip(b"\x00")

    name = args.name.encode()[:32].ljust(32, b"\x00")
    dcrc = crc32(data)
    # header with hcrc field zeroed, then patch it in
    hdr = struct.pack(">IIIIIIIBBBB32s",
                      MAGIC, 0, int(time.time()), len(data),
                      args.load, args.entry, dcrc,
                      args.os, args.arch, args.type, args.comp, name)
    hcrc = crc32(hdr)
    hdr = hdr[:4] + struct.pack(">I", hcrc) + hdr[8:]

    with open(args.dst, "wb") as f:
        f.write(hdr)
        f.write(data)
    print(f"{args.dst}: {len(data)} bytes payload, load={args.load:#x} "
          f"entry={args.entry:#x} hcrc={hcrc:#010x} dcrc={dcrc:#010x}")


if __name__ == "__main__":
    main()
