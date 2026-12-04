#!/usr/bin/env python3
"""Patch the root md5crypt hash inside an Artosyn AR9201 uImage kernel.

The hash lives in the kernel's built-in initramfs, which is stored as a
legacy-LZ4 frame inside the self-extracting kernel payload (and, on this
kernel, the initramfs itself is a second legacy-LZ4 frame).  The hash is
emitted as an LZ4 literal, so a same-length replacement is safe: it changes
literal bytes only, not block sizes, offsets or decoded lengths.

The tool:
  1. verifies the uImage header CRCs before touching anything;
  2. finds exactly one full md5crypt hash followed by ':' (the passwd field);
  3. replaces it with a same-length known hash (default: artosyn);
  4. recomputes ih_dcrc and ih_hcrc;
  5. recursively decodes legacy-LZ4 frames and checks the initramfs passwd.

Usage:
  tools/patch-kernel-root.py <in.img> <out.img> [--hash HASH] [--no-deep]

Default HASH is the alpha-kernel hash for password "artosyn":
  $1$GwSWKfha$iuZRv1S/PxIoIPNgFT68/
"""

import argparse
import os
import re
import struct
import subprocess
import sys
import zlib

IMG_MAGIC = 0x27051956
IH_SIZE = 64
DEFAULT_HASH = b"$1$GwSWKfha$iuZRv1S/PQxIoIPNgFT68/"
HASH_RE = re.compile(rb"\$1\$[./0-9A-Za-z]{1,8}\$[./0-9A-Za-z]{22}(?=:)")
LZ4_LEGACY = b"\x02\x21\x4c\x18"


def uimage_header(data):
    if len(data) < IH_SIZE:
        raise SystemExit("file shorter than a uImage header")
    (magic, hcrc, timestamp, size, load, entry, dcrc,
     os_, arch, typ, comp, name) = struct.unpack(">IIIIIIIBBBB32s", data[:IH_SIZE])
    if magic != IMG_MAGIC:
        raise SystemExit("not a uImage (magic 0x%08x)" % magic)
    return dict(hcrc=hcrc, timestamp=timestamp, size=size, load=load, entry=entry,
                dcrc=dcrc, os=os_, arch=arch, type=typ, comp=comp,
                name=name.split(b"\0")[0].decode("latin1"))


def crc_header(data):
    h = bytearray(data[:IH_SIZE])
    h[4:8] = b"\0\0\0\0"
    return zlib.crc32(h) & 0xFFFFFFFF


def check_header(data, hdr):
    body = data[IH_SIZE:IH_SIZE + hdr["size"]]
    dc = zlib.crc32(body) & 0xFFFFFFFF
    hc = crc_header(data)
    return dc == hdr["dcrc"], hc == hdr["hcrc"], dc, hc


def decode_lz4(blob):
    """Decode a legacy-LZ4 stream; trailing data makes lz4 exit 1, which is OK."""
    try:
        r = subprocess.run(["lz4", "-d", "-c"], input=blob,
                           stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                           timeout=60)
    except (OSError, subprocess.TimeoutExpired):
        return None
    if r.returncode in (0, 1) and r.stdout:
        return r.stdout
    return None


def parse_cpio(data):
    """Return [(name, payload)] for a newc archive, or None."""
    off = 0
    out = []
    while off + 110 <= len(data):
        if data[off:off + 6] != b"070701":
            return None
        try:
            v = [int(data[off + 6 + i * 8:off + 6 + (i + 1) * 8], 16) for i in range(13)]
        except ValueError:
            return None
        fsize, namesize = v[6], v[11]
        if namesize == 0 or namesize > 4096 or fsize > 64 * 1024 * 1024:
            return None
        name = data[off + 110:off + 110 + namesize - 1]
        dstart = (off + 110 + namesize + 3) & ~3
        if dstart + fsize > len(data):
            return None
        out.append((name, data[dstart:dstart + fsize]))
        off = (dstart + fsize + 3) & ~3
        if name == b"TRAILER!!!":
            return out
    return None


def find_archives(data, depth=0, max_depth=3):
    """Decode every plausible legacy-LZ4 frame and return newc archives."""
    if depth > max_depth:
        return []
    found = []
    for m in re.finditer(re.escape(LZ4_LEGACY), data):
        out = decode_lz4(data[m.start():])
        if not out:
            continue
        entries = parse_cpio(out)
        if entries:
            found.append(entries)
        if LZ4_LEGACY in out:
            found.extend(find_archives(out, depth + 1, max_depth))
    return found


def verify_deep(path, expected_hash, password):
    data = open(path, "rb").read()
    hdr = uimage_header(data)
    payload = data[IH_SIZE:IH_SIZE + hdr["size"]]
    archives = find_archives(payload)
    if not archives:
        print("deep: no initramfs archive decoded", file=sys.stderr)
        return False
    ok = False
    for entries in archives:
        for name, blob in entries:
            if name != b"etc/passwd":
                continue
            text = blob.decode("latin1")
            root = [l for l in text.splitlines() if l.startswith("root:")]
            if not root:
                continue
            h = root[0].split(":")[1].encode()
            print("deep: %d cpio entries, root hash %s" % (len(entries), h.decode()))
            if h != expected_hash:
                print("deep: hash does not match the requested one", file=sys.stderr)
                return False
            # Ask OpenSSL to confirm the password against this hash.
            salt = h.split(b"$")[2].decode()
            try:
                r = subprocess.run(["openssl", "passwd", "-1", "-salt", salt, password],
                                   stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                                   timeout=10)
                if r.returncode == 0 and r.stdout.strip() == h:
                    print("deep: password '%s' verified against the patched hash" % password)
                else:
                    print("deep: password verification failed", file=sys.stderr)
                    return False
            except OSError:
                print("deep: openssl not available, skipped password check")
            ok = True
    if not ok:
        print("deep: no etc/passwd found in decoded archives", file=sys.stderr)
    return ok


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("input")
    ap.add_argument("output", nargs="?")
    ap.add_argument("--hash", default=DEFAULT_HASH.decode(),
                    help="replacement md5crypt hash (34 chars)")
    ap.add_argument("--password", default="artosyn",
                    help="password to verify in --deep mode")
    ap.add_argument("--no-deep", action="store_true", help="skip LZ4/cpio verification")
    ap.add_argument("--verify-only", action="store_true",
                    help="do not patch; verify header CRCs and decoded passwd")
    args = ap.parse_args()

    new = args.hash.encode()
    if not re.fullmatch(rb"\$1\$[./0-9A-Za-z]{1,8}\$[./0-9A-Za-z]{22}", new):
        raise SystemExit("replacement is not a 34-char md5crypt hash")
    if len(new) != 34:
        raise SystemExit("replacement must be exactly 34 bytes")

    data = bytearray(open(args.input, "rb").read())
    hdr = uimage_header(data)
    dc_ok, hc_ok, dc, hc = check_header(data, hdr)
    print("source: %s size=%d load=0x%08x entry=0x%08x dcrc=%08x hcrc=%08x"
          % (os.path.basename(args.input), hdr["size"], hdr["load"], hdr["entry"], dc, hc))
    if not dc_ok or not hc_ok:
        raise SystemExit("source uImage CRCs are invalid (dcrc_ok=%s hcrc_ok=%s)" % (dc_ok, hc_ok))

    if not args.verify_only and not args.output:
        raise SystemExit("output path is required unless --verify-only is used")

    if args.verify_only:
        payload = bytes(data[IH_SIZE:IH_SIZE + hdr["size"]])
        if payload.count(new) != 1:
            raise SystemExit("requested hash does not occur exactly once in the payload")
        if not args.no_deep and not verify_deep(args.input, new, args.password):
            raise SystemExit("deep verification failed")
        print("OK (verify-only): %s uses password '%s'" % (args.input, args.password))
        return

    payload = bytes(data[IH_SIZE:IH_SIZE + hdr["size"]])
    matches = list(HASH_RE.finditer(payload))
    if len(matches) != 1:
        raise SystemExit("expected exactly one md5crypt passwd hash, found %d" % len(matches))
    off = IH_SIZE + matches[0].start()
    old = matches[0].group(0)
    print("found hash at 0x%x: %s" % (off, old.decode()))
    if old == new:
        raise SystemExit("kernel already uses the requested hash")
    if len(old) != len(new):
        raise SystemExit("old/new hash lengths differ (%d vs %d)" % (len(old), len(new)))

    data[off:off + len(new)] = new

    ndc = zlib.crc32(bytes(data[IH_SIZE:IH_SIZE + hdr["size"]])) & 0xFFFFFFFF
    data[0x18:0x1c] = struct.pack(">I", ndc)
    nhc = crc_header(data)
    data[4:8] = struct.pack(">I", nhc)

    open(args.output, "wb").write(data)
    os.chmod(args.output, 0o644)

    chk = open(args.output, "rb").read()
    h2 = uimage_header(chk)
    dc2, hc2, _, _ = check_header(chk, h2)
    new_count = chk.count(new)
    old_count = chk.count(old)
    print("patched: dcrc=%08x hcrc=%08x new_hash_count=%d old_hash_count=%d"
          % (h2["dcrc"], h2["hcrc"], new_count, old_count))
    if not (dc2 and hc2) or new_count != 1 or old_count != 0:
        raise SystemExit("post-patch verification failed")

    if not args.no_deep:
        if not verify_deep(args.output, new, args.password):
            raise SystemExit("deep verification failed")

    print("OK: %s (password: %s)" % (args.output, args.password))


if __name__ == "__main__":
    main()
