#!/usr/bin/env python3
"""Send a 260-byte 'ucmd' message to the VTX test_hid_service.

The service's message parser checks len == 0x104 (260):
  [0:4]  'ucmd'
  [4:]   up to 256 bytes of payload

The payload is handed to the VTX command/BB bridge. This tool tries the raw
260-byte message and a 4-byte-length-prefixed variant, padded to the 1024-byte
HID output report, and prints any HID response.

Run as root:
    sudo python3 tools/vtx-hid-ucmd.py 'touch /usrdata/sirius-clean-system-flag'
"""
import glob
import os
import select
import struct
import sys
import time


def find_vtx():
    for node in sorted(glob.glob("/dev/hidraw*")):
        try:
            with open("/sys/class/hidraw/%s/device/uevent" % os.path.basename(node)) as f:
                text = f.read()
        except OSError:
            continue
        if "Artosyn Sirius" in text or "00001D6B" in text:
            return node
    return None


def main():
    if len(sys.argv) < 2:
        print("usage: %s <payload> [report-size]" % sys.argv[0])
        return 1
    if os.geteuid() != 0:
        print("run as root (sudo)")
        return 1
    payload = sys.argv[1].encode()[:256]
    node = find_vtx()
    if not node:
        print("VTX HID not found")
        return 1
    print("using", node, "payload", payload.decode(errors="replace"))
    fd = os.open(node, os.O_RDWR)

    msg = b"ucmd" + payload.ljust(256, b"\0")          # 260 bytes
    variants = [
        ("raw260", msg),
        ("len260+msg", struct.pack("<I", 260) + msg),
        ("msg+pad1024", msg.ljust(1024, b"\0")),
        ("len1024+msg", struct.pack("<I", 1024) + msg),
    ]
    for name, data in variants:
        if len(data) < 1024:
            data = data.ljust(1024, b"\0")
        print("write", name, "len", len(data), "head", data[:12].hex())
        try:
            os.write(fd, data)
        except OSError as e:
            print("  write failed:", e)
            continue
        ready, _, _ = select.select([fd], [], [], 0.8)
        if ready:
            try:
                r = os.read(fd, 4096)
                print("  response:", r[:128].hex(), r[:128])
            except OSError as e:
                print("  read failed:", e)
        time.sleep(0.5)
    os.close(fd)
    return 0


if __name__ == "__main__":
    sys.exit(main())
