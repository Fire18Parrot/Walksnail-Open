#!/usr/bin/env python3
"""Inspect, verify, extract and repack Artosyn A7 RTOS OTRA images.

The V1 boot_assist loader checks a 0x40-byte OTRA header and a 32-bit
byte-sum of the payload; there is no signature. This tool reproduces that
check and can repack a modified payload with a correct checksum.

Usage:
  rtos_img.py info IMG
  rtos_img.py verify IMG
  rtos_img.py extract IMG OUT.bin
  rtos_img.py repack IMG OUT.img [--payload NEW.bin] [--patch OFF:HEX ...]

Header:
  +0x00  magic 'OTRA' (0x4152544f)
  +0x0c  load/entry address
  +0x10  payload size
  +0x24  expected payload byte-sum (mod 2^32)
  +0x40  payload
"""
import argparse
import struct
import sys

MAGIC = 0x4152544F
HDR = 0x40


def load(path):
    with open(path, "rb") as f:
        data = f.read()
    if len(data) < HDR:
        raise SystemExit("short image")
    magic, = struct.unpack_from("<I", data, 0)
    load_addr, = struct.unpack_from("<I", data, 0x0C)
    size, = struct.unpack_from("<I", data, 0x10)
    checksum, = struct.unpack_from("<I", data, 0x24)
    if magic != MAGIC:
        raise SystemExit("bad OTRA magic: 0x%08x" % magic)
    if HDR + size > len(data):
        raise SystemExit("payload size 0x%x exceeds file" % size)
    return data, load_addr, size, checksum


def bsum(payload):
    return sum(payload) & 0xFFFFFFFF


def cmd_info(args):
    data, load_addr, size, checksum = load(args.img)
    payload = data[HDR:HDR + size]
    print("file        %s" % args.img)
    print("file size   0x%x (%d)" % (len(data), len(data)))
    print("load addr   0x%08x" % load_addr)
    print("payload     0x%x (%d)" % (size, size))
    print("hdr sum     0x%08x" % checksum)
    print("calc sum    0x%08x %s" % (bsum(payload), "OK" if bsum(payload) == checksum else "MISMATCH"))


def cmd_verify(args):
    data, load_addr, size, checksum = load(args.img)
    payload = data[HDR:HDR + size]
    got = bsum(payload)
    if got != checksum:
        print("checksum MISMATCH: header 0x%08x, calc 0x%08x" % (checksum, got))
        return 1
    print("OK: load=0x%08x size=0x%x sum=0x%08x" % (load_addr, size, got))
    return 0


def cmd_extract(args):
    data, load_addr, size, checksum = load(args.img)
    with open(args.out, "wb") as f:
        f.write(data[HDR:HDR + size])
    print("wrote %s (0x%x bytes)" % (args.out, size))


def cmd_repack(args):
    data, load_addr, size, checksum = load(args.img)
    hdr = bytearray(data[:HDR])
    payload = bytearray(data[HDR:HDR + size])
    if args.payload:
        with open(args.payload, "rb") as f:
            payload = bytearray(f.read())
    for p in args.patch or []:
        try:
            off_s, val_s = p.split(":", 1)
            off = int(off_s, 0)
            val = int(val_s, 0)
        except ValueError:
            raise SystemExit("bad --patch %r (want OFF:HEX)" % p)
        if off < 0 or off >= len(payload):
            raise SystemExit("patch offset 0x%x outside payload" % off)
        payload[off] = val & 0xFF
    new_sum = bsum(payload)
    struct.pack_into("<I", hdr, 0x10, len(payload))
    struct.pack_into("<I", hdr, 0x24, new_sum)
    with open(args.out, "wb") as f:
        f.write(hdr)
        f.write(payload)
    print("wrote %s: load=0x%08x size=0x%x sum=0x%08x" %
          (args.out, load_addr, len(payload), new_sum))


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)

    p = sub.add_parser("info")
    p.add_argument("img")
    p.set_defaults(func=cmd_info)

    p = sub.add_parser("verify")
    p.add_argument("img")
    p.set_defaults(func=cmd_verify)

    p = sub.add_parser("extract")
    p.add_argument("img")
    p.add_argument("out")
    p.set_defaults(func=cmd_extract)

    p = sub.add_parser("repack")
    p.add_argument("img")
    p.add_argument("out")
    p.add_argument("--payload")
    p.add_argument("--patch", action="append")
    p.set_defaults(func=cmd_repack)

    args = ap.parse_args()
    sys.exit(args.func(args) or 0)


if __name__ == "__main__":
    main()
