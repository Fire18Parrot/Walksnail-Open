#!/usr/bin/env python3
"""Verify an OTRA image signature against the stock Artosyn public key.

The Artosyn OTRA signature is raw RSA: the 256-byte signature at 0x60 is the
SHA-256 of the payload (from 0x160 to end of file) raised to the private
exponent, and verification is `pow(sig, e, n)` compared to the left-zero-padded
digest.  There is no PKCS#1 padding, so `openssl dgst -verify` does not work.

Usage:
  otra_verify.py <image.img> [public_key.pem]

The public key is DER-encoded SubjectPublicKeyInfo (the stock file is
`artosyn_upgrade_public_rsa2048.pem`).  Exit code 0 if verified.
"""
import hashlib
import struct
import sys

from cryptography.hazmat.primitives.asymmetric import rsa
from cryptography.hazmat.primitives import serialization


def load_pubkey(path):
    data = open(path, "rb").read()
    if data.startswith(b"-----BEGIN"):
        return serialization.load_pem_public_key(data)
    return serialization.load_der_public_key(data)


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    img_path = sys.argv[1]
    key_path = sys.argv[2] if len(sys.argv) > 2 else (
        "/home/cynyx/Walksnail-Open/work/sky_extracted/initramfs/etc/"
        "artosyn_upgrade_public_rsa2048.pem")
    d = open(img_path, "rb").read()
    if d[:4] != b"OTRA":
        print("not an OTRA image")
        return 2
    sig = d[0x60:0x160]
    payload = d[0x160:]
    digest = hashlib.sha256(payload).digest()
    pub = load_pubkey(key_path)
    n = pub.public_numbers().n
    e = pub.public_numbers().e
    recovered = pow(int.from_bytes(sig, "big"), e, n).to_bytes(256, "big")
    ok = recovered.endswith(digest)
    print("file            :", img_path)
    print("payload bytes   :", len(payload))
    print("sha256(payload) :", digest.hex())
    print("recovered tail  :", recovered[-32:].hex())
    print("signature       :", "OK (raw RSA, stock key)" if ok else "MISMATCH")
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
