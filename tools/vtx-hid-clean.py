#!/usr/bin/env python3
"""Send the Artosyn/Walksnail VTX HID 'hert' command with subcommand 4.

The VTX runs /local/usr/bin/test_hid_service (run.sh line 404). Its HID report
descriptor is vendor-defined, no report ID:

  input : 64 bits x 64  = 512 bytes
  output: 128 bits x 64 = 1024 bytes

The service's command check compares the first 4 bytes to "hert" and uses the
next 4 bytes as a little-endian subcommand. Subcommand 4 executes
`touch /factory/sirius-clean-system-flag`.

The hidraw node is root-only, so run this with sudo:

    sudo python3 tools/vtx-hid-clean.py

It tries several report lengths/offsets and prints any response. If the VTX
reboots, the command was accepted; the clean-system path then runs the SD
updater.
"""
import glob
import os
import select
import struct
import sys
import time


def find_vtx_hidraw():
    for node in sorted(glob.glob("/dev/hidraw*")):
        name = "/sys/class/hidraw/%s/device/uevent" % os.path.basename(node)
        try:
            with open(name) as f:
                text = f.read()
        except OSError:
            continue
        if "Artosyn Sirius" in text or "00001D6B" in text:
            return node
    return None


def send(fd, payload):
    os.write(fd, payload)
    ready, _, _ = select.select([fd], [], [], 0.5)
    if not ready:
        return b""
    try:
        return os.read(fd, 4096)
    except OSError:
        return b""


def main():
    if os.geteuid() != 0:
        print("run as root (sudo) so /dev/hidraw* can be opened")
        return 1
    node = find_vtx_hidraw()
    if not node:
        print("VTX HID (Artosyn Sirius) not found")
        return 1
    print("using", node)
    fd = os.open(node, os.O_RDWR)
    cmd = b"hert" + struct.pack("<I", 4)

    # Full descriptor-sized output report first, then shorter variants.
    variants = []
    for size in (1024, 512, 64, 8):
        variants.append((size, cmd + b"\0" * (size - len(cmd))))
    # Some HID stacks prepend a report ID byte.
    variants.append((1025, b"\0" + cmd + b"\0" * (1025 - 1 - len(cmd))))

    for size, payload in variants:
        print("write len=%d head=%s" % (size, payload[:12].hex()))
        resp = send(fd, payload)
        if resp:
            print("  response:", resp[:64].hex())
        time.sleep(0.8)
    os.close(fd)
    print("done - if the VTX rebooted, it accepted the command")
    return 0


if __name__ == "__main__":
    sys.exit(main())
