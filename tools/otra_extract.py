#!/usr/bin/env python3
"""OTRA v4 image parser/extractor for Artosyn AR9201 Walksnail Avatar firmware.

Header layout (little-endian), derived from fpv-wtf/ar-firmware-tools otra.ksy
with the correction that the 224-byte "unknown2" region is the tail of a
256-byte signature (hash=32 bytes, sig=256 bytes):
  0x00 magic "OTRA"
  0x04 u16 hash_size (32)
  0x06 u16 sig_size  (0x100 -> 256 bytes)
  0x08 u64 img_size
  0x10 u32 rom_size
  0x14 u32 loader_size
  0x18 u32 env_size
  0x1c u16 version_size
  0x1e u16 partitions0
  0x20 u16 compressed
  0x22 u16 segments0
  0x24 u8  partitions1
  0x25 u8  segments1
  0x26 u8  flash_type
  0x27 u8  header_version
  0x28 u16 sig_realsize
  0x2a u32 object_version
  0x2e u32 depend_version
  0x32 14 bytes reserved
  0x40 hash (hash_size bytes)
  ...  signature (sig_size bytes)
  header_ext (if header_version > 3): 16-byte sdk_version string + 16-byte part_flag
  rom (rom_size bytes)
  loader (loader_size bytes)
  env (env_size bytes)
  part_info0 x partitions0 (52 bytes each)
  part_info1 x partitions1 (52 bytes each)
  segment_info0 x segments0 (32 bytes each)
  segment_info1 x segments1 (32 bytes each)
  segment payloads at absolute img_offset, LZO1X-compressed if compressed != 0
"""
import ctypes
import ctypes.util
import struct
import sys
import os

LZO = ctypes.CDLL(ctypes.util.find_library("lzo2") or "liblzo2.so.2")


def lzo1x_decompress(src: bytes, dst_len: int) -> bytes:
    dst = ctypes.create_string_buffer(dst_len)
    out_len = ctypes.c_size_t(dst_len)
    rc = LZO.lzo1x_decompress_safe(
        src, ctypes.c_size_t(len(src)),
        dst, ctypes.byref(out_len), None,
    )
    if rc != 0:
        raise RuntimeError(f"lzo1x_decompress_safe failed rc={rc} (src {len(src)} -> dst {dst_len}, produced {out_len.value})")
    return dst.raw[:out_len.value]


class OtraImage:
    def __init__(self, data: bytes, base: int = 0):
        self.data = data
        self.base = base
        d = data
        assert d[base:base + 4] == b"OTRA", "not an OTRA image"
        (self.hash_size, self.sig_size) = struct.unpack_from("<HH", d, base + 4)
        self.img_size = struct.unpack_from("<Q", d, base + 8)[0]
        self.rom_size, self.loader_size, self.env_size = struct.unpack_from("<III", d, base + 0x10)
        self.version_size, self.partitions0 = struct.unpack_from("<HH", d, base + 0x1c)
        self.compressed, self.segments0 = struct.unpack_from("<HH", d, base + 0x20)
        self.partitions1, self.segments1, self.flash_type, self.header_version = struct.unpack_from("<BBBB", d, base + 0x24)
        self.sig_realsize = struct.unpack_from("<H", d, base + 0x28)[0]
        self.object_version, self.depend_version = struct.unpack_from("<II", d, base + 0x2a)
        p = base + 0x40
        self.hash = d[p:p + self.hash_size]; p += self.hash_size
        self.signature = d[p:p + self.sig_size]; p += self.sig_size
        self.sdk_version = None
        self.part_flag = None
        if self.header_version > 3:
            self.sdk_version = d[p:p + 16].split(b"\0")[0].decode("utf-8", "replace"); p += 16
            self.part_flag = d[p:p + 16]; p += 16
        self.rom_off = p
        self.rom = d[p:p + self.rom_size]; p += self.rom_size
        self.loader_off = p
        self.loader = d[p:p + self.loader_size]; p += self.loader_size
        self.env_off = p
        self.env = d[p:p + self.env_size]; p += self.env_size
        self.part_info0 = [self._part(p + i * 52) for i in range(self.partitions0)]
        p += self.partitions0 * 52
        self.part_info1 = [self._part(p + i * 52) for i in range(self.partitions1)]
        p += self.partitions1 * 52
        self.segment_info0 = [self._seg(p + i * 32) for i in range(self.segments0)]
        p += self.segments0 * 32
        self.segment_info1 = [self._seg(p + i * 32) for i in range(self.segments1)]
        p += self.segments1 * 32
        self.meta_end = p

    def _part(self, o):
        name = self.data[o:o + 32].split(b"\0")[0].decode("utf-8", "replace")
        flash_off, length = struct.unpack_from("<QQ", self.data, o + 32)
        upgrade = struct.unpack_from("<I", self.data, o + 48)[0]
        return {"name": name, "flash_offset": flash_off, "length": length, "upgrade": upgrade}

    def _seg(self, o):
        img_off, flash_off, csize, dsize = struct.unpack_from("<QQQQ", self.data, o)
        return {"img_offset": img_off, "flash_offset": flash_off, "compressed_size": csize, "decompressed_size": dsize}

    def segment_bytes(self, seg):
        raw = self.data[seg["img_offset"]:seg["img_offset"] + seg["compressed_size"]]
        if self.compressed:
            return lzo1x_decompress(raw, seg["decompressed_size"])
        return raw


def main():
    path = sys.argv[1]
    outdir = sys.argv[2]
    data = open(path, "rb").read()
    img = OtraImage(data)
    os.makedirs(outdir, exist_ok=True)
    print(f"file: {path} ({len(data)} bytes)")
    print(f"header_version={img.header_version} hash={img.hash_size}B sig={img.sig_size}B sig_real={img.sig_realsize}")
    print(f"sdk_version={img.sdk_version!r} compressed={img.compressed}")
    print(f"rom={img.rom_size} loader={img.loader_size} env={img.env_size}")
    print(f"partitions0={img.partitions0} segments0={img.segments0} partitions1={img.partitions1} segments1={img.segments1}")
    print(f"metadata_end={img.meta_end:#x}")
    open(os.path.join(outdir, "rom.bin"), "wb").write(img.rom)
    open(os.path.join(outdir, "loader.bin"), "wb").write(img.loader)
    if img.env:
        open(os.path.join(outdir, "env.bin"), "wb").write(img.env)
    for part in img.part_info0 + img.part_info1:
        print(f"  part {part['name']:10s} flash={part['flash_offset']:#010x} len={part['length']:#010x} upgrade={part['upgrade']}")
    # map segments to partitions by flash offset, then append segments per partition
    parts = img.part_info0 + img.part_info1
    outs = {}
    for idx, seg in enumerate(img.segment_info0 + img.segment_info1):
        owner = None
        for part in parts:
            if part["flash_offset"] <= seg["flash_offset"] < part["flash_offset"] + part["length"]:
                owner = part["name"]
                break
        print(f"  seg {idx:2d} img={seg['img_offset']:#010x} c={seg['compressed_size']:#x} d={seg['decompressed_size']:#x} part={owner}")
        blob = img.segment_bytes(seg)
        key = owner or f"seg{idx}"
        fname = os.path.join(outdir, key + ".img")
        mode = "ab" if key in outs else "wb"
        with open(fname, mode) as f:
            f.write(blob)
        outs[key] = outs.get(key, 0) + len(blob)
    print("extracted:", {k: hex(v) for k, v in outs.items()})


if __name__ == "__main__":
    main()
