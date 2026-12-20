#!/usr/bin/env python3
"""Repack an Artosyn OTRA v4 update image with new partition payloads.

The base image supplies the fixed header, the 32-byte extension (SDK version),
rom, loader, env and the partition table.  The tool then:

  * replaces the payload of any partition given with --part NAME=FILE;
  * sets upgrade flags (--upgrade NAME=0|1);
  * drops every segment of a partition whose upgrade flag ends up 0
    (the stock 39.44.x images already ship `kernel upgrade=0` with no segment);
  * splits each payload into 0x400000-byte chunks and LZO1X-compresses them
    (same layout as the vendor images: segments follow the metadata directly);
  * copies the 4 KiB trailer that follows the last segment in vendor images
    (header extension read by libar_flash get_hdr_ext() from file end - 4096:
    version string at 0, per-partition A/B flags at 0x80, part_status at
    0x100); --trailer-version sets its version string.  Without it the
    updater reads compressed data as flags and its sanity check fails
    ("check partitions valid rule failed", goggles show "No upgrade");
  * rewrites img_size (= file length - 0x160, as in the vendor images), the segment table, sha256(image[0x160:]) at 0x40;
  * writes the signature at 0x60: zero (default), kept from the base
    (--keep-signature, only meaningful if the payload is unchanged), or raw-RSA
    signed with a private key (--sign-key PEM).

Usage:
  otra_build.py BASE.img OUT.img [--part NAME=FILE ...] [--upgrade NAME=0|1 ...]
                [--pad NAME] [--sign-key key.pem | --keep-signature]
                [--object-version N] [--depend-version N] [--trailer-version X.Y.Z]

--pad NAME pads that partition's payload with 0xff to the full partition
length (recommended for JFFS2 partitions so no stale nodes survive even if an
updater only erases what it writes).

The output is verified by re-parsing it with otra_extract.OtraImage and
decompressing every segment.  Nothing is written to any device.
"""
import argparse
import ctypes
import ctypes.util
import hashlib
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from otra_extract import OtraImage, lzo1x_decompress  # noqa: E402

LZO = ctypes.CDLL(ctypes.util.find_library("lzo2") or "liblzo2.so.2")
CHUNK = 0x400000
HASH_OFF, SIG_OFF, SIGNED_OFF = 0x40, 0x60, 0x160
PART_REC, SEG_REC = 52, 32
TRAILER = 4096


def lzo1x_1_compress(src: bytes) -> bytes:
    if LZO.__lzo_init_v2(1, -1, -1, -1, -1, -1, -1, -1, -1, -1) != 0:
        raise RuntimeError("lzo_init failed")
    out = ctypes.create_string_buffer(len(src) + len(src) // 16 + 64 + 3)
    out_len = ctypes.c_size_t(0)
    wrk = ctypes.create_string_buffer(1 << 20)  # >= LZO1X_1_MEM_COMPRESS on any ABI
    rc = LZO.lzo1x_1_compress(src, ctypes.c_size_t(len(src)), out, ctypes.byref(out_len), wrk)
    if rc != 0:
        raise RuntimeError(f"lzo1x_1_compress rc={rc}")
    return out.raw[:out_len.value]


def parse_kv(items, conv=str):
    out = {}
    for it in items or []:
        if "=" not in it:
            raise SystemExit(f"expected NAME=VALUE, got {it!r}")
        k, v = it.split("=", 1)
        out[k] = conv(v)
    return out


def raw_rsa_sign(digest: bytes, key_path: str) -> bytes:
    from cryptography.hazmat.primitives import serialization
    key = serialization.load_pem_private_key(open(key_path, "rb").read(), password=None)
    nums = key.private_numbers()
    n, d = nums.public_numbers.n, nums.d
    if n.bit_length() != 2048:
        raise SystemExit("signing key must be RSA-2048")
    sig = pow(int.from_bytes(digest, "big"), d, n)
    return sig.to_bytes(256, "big")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("base")
    ap.add_argument("out")
    ap.add_argument("--part", action="append", help="NAME=FILE payload replacement")
    ap.add_argument("--upgrade", action="append", help="NAME=0|1")
    ap.add_argument("--pad", action="append", default=[], help="pad NAME to its partition length")
    g = ap.add_mutually_exclusive_group()
    g.add_argument("--sign-key")
    g.add_argument("--keep-signature", action="store_true")
    ap.add_argument("--object-version", type=lambda s: int(s, 0))
    ap.add_argument("--depend-version", type=lambda s: int(s, 0))
    ap.add_argument("--trailer-version", help="version string for the 4 KiB trailer")
    a = ap.parse_args()

    base = open(a.base, "rb").read()
    img = OtraImage(base)
    if img.header_version != 4 or img.hash_size != 32 or img.sig_size != 0x100:
        raise SystemExit("unexpected OTRA header (need v4, 32-byte hash, 256-byte sig)")
    if img.partitions1 or img.segments1:
        raise SystemExit("images with a second partition/segment table are not supported")

    seg_end = max(s["img_offset"] + s["compressed_size"] for s in img.segment_info0)
    if len(base) - seg_end != TRAILER:
        raise SystemExit(f"base has {len(base) - seg_end} bytes after its last segment, expected a {TRAILER}-byte trailer")
    trailer = bytearray(base[seg_end:])
    if a.trailer_version:
        v = a.trailer_version.encode()
        if len(v) >= 0x80:
            raise SystemExit("--trailer-version too long")
        trailer[0:0x80] = v + b"\0" * (0x80 - len(v))

    parts = img.part_info0
    names = [p["name"] for p in parts]
    repl = parse_kv(a.part)
    flags = parse_kv(a.upgrade, int)
    for n in list(repl) + list(flags) + a.pad:
        if n not in names:
            raise SystemExit(f"unknown partition {n!r}; have {names}")

    # Current payload of every partition, from the base segments.
    payload = {}
    for seg in img.segment_info0:
        owner = next(p["name"] for p in parts
                     if p["flash_offset"] <= seg["flash_offset"] < p["flash_offset"] + p["length"])
        payload.setdefault(owner, bytearray()).extend(img.segment_bytes(seg))
    for n, f in repl.items():
        payload[n] = bytearray(open(f, "rb").read())
    for p in parts:
        if p["name"] in flags:
            p["upgrade"] = flags[p["name"]]
        if p["name"] in repl and p["name"] not in flags:
            p["upgrade"] = 1

    # Assemble the segment list.
    segs = []  # (flash_offset, raw bytes)
    for p in parts:
        if not p["upgrade"]:
            continue
        data = payload.get(p["name"])
        if data is None:
            raise SystemExit(f"partition {p['name']} has upgrade=1 but no payload")
        if p["name"] in a.pad:
            data = data + b"\xff" * (p["length"] - len(data))
        if len(data) > p["length"]:
            raise SystemExit(f"{p['name']}: payload 0x{len(data):x} > partition 0x{p['length']:x}")
        for off in range(0, len(data), CHUNK):
            segs.append((p["flash_offset"] + off, bytes(data[off:off + CHUNK])))

    # Metadata = header..end of partition table, then a new segment table.
    part_tab_off = img.env_off + img.env_size
    meta = bytearray(base[:part_tab_off])
    for i, p in enumerate(parts):
        rec = bytearray(base[part_tab_off + i * PART_REC: part_tab_off + (i + 1) * PART_REC])
        struct.pack_into("<I", rec, 48, p["upgrade"])
        meta += rec
    seg_tab_off = len(meta)
    meta += b"\0" * (SEG_REC * len(segs))
    body = bytearray()
    cursor = len(meta)
    for i, (foff, raw) in enumerate(segs):
        c = lzo1x_1_compress(raw) if img.compressed else raw
        if img.compressed and lzo1x_decompress(c, len(raw)) != raw:
            raise SystemExit("LZO round-trip failed")
        struct.pack_into("<QQQQ", meta, seg_tab_off + i * SEG_REC, cursor, foff, len(c), len(raw))
        body += c
        cursor += len(c)
    out = meta + body + trailer

    struct.pack_into("<Q", out, 0x08, len(out) - SIGNED_OFF)  # img_size counts the signed part only
    struct.pack_into("<H", out, 0x22, len(segs))
    if a.object_version is not None:
        struct.pack_into("<I", out, 0x2A, a.object_version)
    if a.depend_version is not None:
        struct.pack_into("<I", out, 0x2E, a.depend_version)
    digest = hashlib.sha256(bytes(out[SIGNED_OFF:])).digest()
    out[HASH_OFF:HASH_OFF + 32] = digest
    if a.sign_key:
        out[SIG_OFF:SIG_OFF + 256] = raw_rsa_sign(digest, a.sign_key)
        sigmode = "raw-RSA signed with " + a.sign_key
    elif a.keep_signature:
        sigmode = "kept from base"
    else:
        out[SIG_OFF:SIG_OFF + 256] = b"\0" * 256
        sigmode = "zero"

    # Verify by re-parsing.
    chk = OtraImage(bytes(out))
    assert chk.segments0 == len(segs) and chk.img_size == len(out) - SIGNED_OFF
    assert bytes(out[-TRAILER:]) == bytes(trailer)
    for seg, (foff, raw) in zip(chk.segment_info0, segs):
        assert seg["flash_offset"] == foff and chk.segment_bytes(seg) == raw
    open(a.out, "wb").write(out)

    print(f"wrote {a.out} ({len(out)} bytes), signature: {sigmode}")
    print(f"sha256(image[0x160:]) = {digest.hex()}")
    tver = bytes(trailer[:0x80]).split(b"\0")[0].decode(errors="replace")
    print(f"trailer: version={tver!r} "
          f"flags={bytes(trailer[0x80:0x90]).hex()} part_status={trailer[0x100]}")
    for p in parts:
        n = p["name"]
        extra = ""
        if p["upgrade"]:
            ln = len(payload[n]) if n not in a.pad else p["length"]
            extra = f" payload=0x{ln:x} sha256={hashlib.sha256(bytes(payload[n])).hexdigest()[:16]}"
            extra += " (replaced)" if n in repl else " (from base)"
        print(f"  {n:10s} upgrade={p['upgrade']}{extra}")


if __name__ == "__main__":
    main()
