#!/usr/bin/env python3
"""Inspect and patch OTRA v4 firmware update files.

What is signed
--------------
The stock verifier (`libar_flash.so: do_verify_image` -> `rsa_verify_image`)
checks a raw-RSA signature over::

    sha256(image[0x160:])

The first 0x160 bytes are not covered: the fixed header, the 32-byte hash, the
256-byte signature, and the optional 32-byte extension (SDK version/part flag).
That includes `object_version` (0x2a) and `depend_version` (0x2e), so those
fields can be changed **without invalidating the vendor signature**.

Everything from 0x160 onward is signed, including the ROM/loader/env blobs,
the partition table (and each partition's `upgrade` flag) and the segment
table.  Changing `upgrade` flags or any payload therefore changes the SHA-256
and the RSA signature no longer matches.  That cannot be fixed without the
vendor private key.  For such changes use either a raw partition write
(U-Boot/Linux, no OTRA verification) or a verifier patched to skip
`rsa_verify_image` (see `analysis/ota-patching.md`).

Usage::

  ota_patch.py info  <image.img> [--key pub.pem]
  ota_patch.py patch <in.img> <out.img> [options]

Options::

  --object-version N           set object_version (unsigned header field)
  --depend-version N           set depend_version (unsigned header field)
  --force-upgrade              set upgrade=1 on every partition (requires --allow-unsigned)
  --upgrade NAME=0|1           set one partition flag (requires --allow-unsigned)
  --zero-signature             zero the 256-byte signature field
  --recompute-hash             recompute sha256(image[0x160:]) (payload edits)
  --allow-unsigned             permit edits inside the signed region
  --key PEM                    verify the RSA signature after patching
"""

import argparse
import hashlib
import struct
import sys

HASH_OFF = 0x40
SIG_OFF = 0x60
PAYLOAD_OFF = 0x160
PART_REC_SIZE = 52


def u32(d, o):
    return struct.unpack_from("<I", d, o)[0]


def p32(d, o, v):
    struct.pack_into("<I", d, o, v & 0xFFFFFFFF)


def header(d):
    if d[:4] != b"OTRA":
        raise SystemExit("not an OTRA image")
    h = {}
    h["hash_size"], h["sig_size"] = struct.unpack_from("<HH", d, 4)
    h["img_size"] = struct.unpack_from("<Q", d, 8)[0]
    h["rom_size"], h["loader_size"], h["env_size"] = struct.unpack_from("<III", d, 0x10)
    h["version_size"], h["partitions0"] = struct.unpack_from("<HH", d, 0x1C)
    h["compressed"], h["segments0"] = struct.unpack_from("<HH", d, 0x20)
    (h["partitions1"], h["segments1"],
     h["flash_type"], h["header_version"]) = struct.unpack_from("<BBBB", d, 0x24)
    h["sig_realsize"] = struct.unpack_from("<H", d, 0x28)[0]
    h["object_version"] = u32(d, 0x2A)
    h["depend_version"] = u32(d, 0x2E)
    h["ext_size"] = 32 if h["header_version"] > 3 else 0
    p = 0x40 + h["hash_size"] + h["sig_size"] + h["ext_size"]
    h["rom_off"] = p
    p += h["rom_size"]
    h["loader_off"] = p
    p += h["loader_size"]
    h["env_off"] = p
    p += h["env_size"]
    h["part0_off"] = p
    p += h["partitions0"] * PART_REC_SIZE
    h["part1_off"] = p
    p += h["partitions1"] * PART_REC_SIZE
    h["seg0_off"] = p
    p += h["segments0"] * 32
    h["seg1_off"] = p
    p += h["segments1"] * 32
    h["meta_end"] = p
    return h


def parts(d, h):
    out = []
    for base, count in ((h["part0_off"], h["partitions0"]),
                        (h["part1_off"], h["partitions1"])):
        for i in range(count):
            o = base + i * PART_REC_SIZE
            name = d[o:o + 32].split(b"\0")[0].decode("latin1")
            flash_off, length = struct.unpack_from("<QQ", d, o + 32)
            upgrade = u32(d, o + 48)
            out.append(dict(off=o, name=name, flash_offset=flash_off,
                            length=length, upgrade=upgrade))
    return out


def digest(d):
    return hashlib.sha256(d[PAYLOAD_OFF:]).digest()


def verify_signature(d, key_path):
    from cryptography.hazmat.primitives import serialization
    raw = open(key_path, "rb").read()
    if raw.startswith(b"-----BEGIN"):
        pub = serialization.load_pem_public_key(raw)
    else:
        pub = serialization.load_der_public_key(raw)
    n, e = pub.public_numbers().n, pub.public_numbers().e
    sig = d[SIG_OFF:SIG_OFF + 256]
    recovered = pow(int.from_bytes(sig, "big"), e, n).to_bytes(256, "big")
    return recovered.endswith(digest(d))


def cmd_info(args):
    d = open(args.image, "rb").read()
    h = header(d)
    print("file             :", args.image)
    print("size             :", len(d))
    print("header_version   :", h["header_version"])
    print("hash/sig         :", h["hash_size"], "/", h["sig_size"])
    print("compressed       :", h["compressed"])
    print("partitions       :", h["partitions0"], "+", h["partitions1"])
    print("segments         :", h["segments0"], "+", h["segments1"])
    print("object_version   : 0x%08x" % h["object_version"])
    print("depend_version   : 0x%08x" % h["depend_version"])
    print("metadata_end     : 0x%x" % h["meta_end"])
    print("sha256(payload)  :", digest(d).hex())
    print("stored hash      :", d[HASH_OFF:HASH_OFF + h["hash_size"]].hex())
    print("signature zero   :", d[SIG_OFF:SIG_OFF + h["sig_size"]] == b"\0" * h["sig_size"])
    print()
    print("%-12s %-12s %-12s %-7s" % ("partition", "flash_off", "length", "upgrade"))
    for p in parts(d, h):
        print("%-12s 0x%08x   0x%08x   %d" %
              (p["name"], p["flash_offset"], p["length"], p["upgrade"]))
    if args.key:
        print("\nsignature        :", "OK" if verify_signature(d, args.key) else "MISMATCH")
    return 0


def cmd_patch(args):
    d = bytearray(open(args.input, "rb").read())
    h = header(d)
    before = digest(d)
    changed = []

    signed_edit = bool(args.force_upgrade or args.upgrade or
                       args.zero_signature or args.recompute_hash)
    if signed_edit and not args.allow_unsigned:
        raise SystemExit(
            "this edit touches the signed region or the signature; "
            "pass --allow-unsigned (the stock RSA signature cannot be regenerated)")

    if args.force_upgrade:
        for p in parts(d, h):
            if p["upgrade"] != 1:
                p32(d, p["off"] + 48, 1)
                changed.append("upgrade %s: 0 -> 1" % p["name"])

    for spec in args.upgrade or []:
        if "=" not in spec:
            raise SystemExit("--upgrade expects NAME=0|1")
        name, val = spec.split("=", 1)
        if val not in ("0", "1"):
            raise SystemExit("--upgrade value must be 0 or 1")
        match = [p for p in parts(d, h) if p["name"] == name]
        if not match:
            raise SystemExit("partition not found: %s" % name)
        for p in match:
            p32(d, p["off"] + 48, int(val))
        changed.append("upgrade %s: -> %s" % (name, val))

    if args.object_version is not None:
        p32(d, 0x2A, args.object_version)
        changed.append("object_version: -> 0x%08x" % (args.object_version & 0xFFFFFFFF))
    if args.depend_version is not None:
        p32(d, 0x2E, args.depend_version)
        changed.append("depend_version: -> 0x%08x" % (args.depend_version & 0xFFFFFFFF))

    if args.zero_signature:
        d[SIG_OFF:SIG_OFF + h["sig_size"]] = b"\0" * h["sig_size"]
        changed.append("signature: zeroed")

    if args.recompute_hash:
        new = digest(d)
        d[HASH_OFF:HASH_OFF + h["hash_size"]] = new
        changed.append("hash: recomputed %s" % new.hex())
    elif digest(d) != before:
        changed.append("hash: payload changed, signature will NOT match")

    open(args.output, "wb").write(d)

    print("patched", args.output)
    for c in changed:
        print("  ", c)
    print("sha256(payload)  :", digest(d).hex())
    if args.key:
        ok = verify_signature(d, args.key)
        print("signature        :", "OK" if ok else "MISMATCH")
        if not ok:
            print("warning: a payload change cannot be re-signed without the vendor key",
                  file=sys.stderr)
    else:
        print("signature        : not checked (pass --key to verify)")
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)

    i = sub.add_parser("info")
    i.add_argument("image")
    i.add_argument("--key", help="public key PEM/DER for signature verification")
    i.set_defaults(func=cmd_info)

    p = sub.add_parser("patch")
    p.add_argument("input")
    p.add_argument("output")
    p.add_argument("--force-upgrade", action="store_true")
    p.add_argument("--upgrade", action="append", metavar="NAME=0|1")
    p.add_argument("--object-version", type=lambda s: int(s, 0))
    p.add_argument("--depend-version", type=lambda s: int(s, 0))
    p.add_argument("--zero-signature", action="store_true")
    p.add_argument("--recompute-hash", action="store_true")
    p.add_argument("--allow-unsigned", action="store_true",
                   help="permit edits inside the signed region / signature")
    p.add_argument("--key")
    p.set_defaults(func=cmd_patch)

    args = ap.parse_args()
    return args.func(args)


if __name__ == "__main__":
    raise SystemExit(main())
