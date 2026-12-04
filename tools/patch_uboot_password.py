#!/usr/bin/env python3
"""Patch the U-Boot console password and fix the non-secure image checksum.

Two U-Boot password schemes are handled:

* MD5 builds (V1 39.44.18): the password check compares MD5(input) to a 16-byte
  literal.  We overwrite that literal with MD5(new_password).
* plaintext builds (alpha 20.22.4 / 23.23.4): the check strcmp()s the input to a
  string literal.  We overwrite that string in place.

The non-secure uboot image header (at the start of uboot0.img) stores the load
address at +0x0c, payload size at +0x10 and a 32-bit byte-sum at +0x20.  After
patching the payload, the byte-sum is recomputed.

Usage:
  patch_uboot_password.py <uboot0.img> <new_password> <out.img> [--scheme md5|plain]
"""
import hashlib
import struct
import sys

V1_MD5_DIGEST_OFF = 0x52037          # gnd 39.44.18 uboot0.img
V1_MD5_DIGEST = bytes.fromhex("83c8629b28f36b88e970c2952c174949")
ALPHA_PLAIN_OFF = 0x61cef            # gnd 20.22.4 uboot0.img
OLD_PLAIN_OFF = 0x61cf7              # gnd 23.23.4 uboot0.img


def payload_span(d):
    load, size = struct.unpack_from("<II", d, 0x0C)
    return 0x40, size, load


def fix_checksum(d, size):
    payload = d[0x40:0x40 + size]
    total = sum(payload) & 0xFFFFFFFF
    struct.pack_into("<I", d, 0x20, total)
    return total


def main():
    if len(sys.argv) < 4:
        print(__doc__)
        return 2
    src, pw, dst = sys.argv[1], sys.argv[2], sys.argv[3]
    scheme = "plain" if "--scheme" in sys.argv and sys.argv[sys.argv.index("--scheme") + 1] == "plain" else None
    d = bytearray(open(src, "rb").read())
    off, size, load = payload_span(d)

    if scheme is None:
        # try md5 by locating the known digest
        i = d.find(V1_MD5_DIGEST)
        if i >= 0:
            digest = hashlib.md5(pw.encode()).digest()
            d[i:i + 16] = digest
            scheme = "md5"
        else:
            # plaintext builds: find a printable NUL-terminated literal near known offsets
            for cand in (ALPHA_PLAIN_OFF, OLD_PLAIN_OFF):
                if d[cand:cand + 4].isalpha():
                    end = d.find(b"\x00", cand)
                    d[cand:end] = pw.encode() + b"\x00"
                    scheme = "plain"
                    break
    elif scheme == "md5":
        i = d.find(V1_MD5_DIGEST)
        if i < 0:
            print("no known MD5 digest found")
            return 2
        d[i:i + 16] = hashlib.md5(pw.encode()).digest()
    else:
        # plaintext: patch all occurrences of the known default
        for default in (b"welcome2anddy",):
            i = d.find(default)
            if i >= 0:
                d[i:i + len(default)] = pw.encode()[:len(default)]
                scheme = "plain"

    if scheme is None:
        print("could not determine password scheme")
        return 2

    chk = fix_checksum(d, size)
    open(dst, "wb").write(d)
    print(f"scheme      : {scheme}")
    print(f"password    : {pw}")
    if scheme == "md5":
        print(f"new digest  : {hashlib.md5(pw.encode()).hexdigest()}")
    print(f"checksum    : {chk:#x}")
    print(f"written     : {dst}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
