#!/usr/bin/env python3
"""Send an 'ucmd' root command to the Goggles X HID gadget (ARTO-framed).

The goggles' test_hid_service
runs `ucmd <cmd>` via popen() as root. Unlike the VTX (raw 260-byte message, see
tools/vtx-hid-ucmd.py), the goggles expect the full 308-byte (0x134) ARTO frame
on USB 1d6b:0104 interface 02 (EP OUT 0x02, EP IN 0x83):

  [0x00] ff 55 ff aa 'ARTO'      magic
  [0x10] u32 = 0x134             total length
  [0x14] 01                      chunk count
  [0x18] 00                      chunk index
  [0x1c] 01                      type
  [0x24] 03                      cmd id = ucmd
  [0x26] 0c                      offset to tag (0x24+0x0c = 0x30)
  [0x28] 01                      flag
  [0x30] 'ucmd'                  tag
  [0x34] <command, NUL-padded, <=256 B>

Default command is the read-only `id` (safe RCE confirmation). Anything else
requires --cmd and runs as ROOT on the goggles -- treat as a device write.

Usage:
  sudo python3 tools/goggles-hid-ucmd.py                 # read-only: ucmd id
  sudo python3 tools/goggles-hid-ucmd.py --cmd 'uname -a'
"""
import argparse, ctypes, struct, sys, time

VID, PID, IFACE, EP_OUT, EP_IN = 0x1d6b, 0x0104, 2, 0x02, 0x83


def build_frame(cmd: bytes) -> bytes:
    if len(cmd) > 256:
        raise ValueError("ucmd payload max 256 bytes (chunk longer commands)")
    b = bytearray(0x134)
    b[0:8] = b"\xff\x55\xff\xaa" + b"ARTO"
    struct.pack_into("<I", b, 0x10, 0x134)  # total length
    b[0x14] = 1                             # chunk count
    b[0x18] = 0                             # chunk index
    b[0x1c] = 1                             # type
    b[0x24] = 3                             # cmd id = ucmd
    b[0x26] = 0x0c                          # offset to tag
    b[0x28] = 1
    b[0x30:0x34] = b"ucmd"
    b[0x34:0x34 + len(cmd)] = cmd
    return bytes(b)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--cmd", default="id",
                    help="shell command to run as root on the goggles (default: id)")
    ap.add_argument("--timeout", type=int, default=2000, help="per-transfer ms")
    args = ap.parse_args()

    import glob, os
    names = ["libusb-1.0.so.0", "libusb-1.0.so"]
    if os.environ.get("LIBUSB"):
        names.insert(0, os.environ["LIBUSB"])
    names += sorted(glob.glob("/nix/store/*libusb*/lib/libusb-1.0.so.0"), reverse=True)
    lib = None
    for name in names:
        try:
            lib = ctypes.CDLL(name); break
        except OSError:
            continue
    if lib is None:
        print("libusb-1.0 not found (set LIBUSB=/path/to/libusb-1.0.so.0)", file=sys.stderr)
        return 2

    lib.libusb_open_device_with_vid_pid.restype = ctypes.c_void_p
    lib.libusb_init(None)
    h = lib.libusb_open_device_with_vid_pid(None, VID, PID)
    if not h:
        print(f"device {VID:04x}:{PID:04x} not found (goggles booted + USB cable?)",
              file=sys.stderr)
        return 1
    h = ctypes.c_void_p(h)
    lib.libusb_set_auto_detach_kernel_driver(h, 1)
    if lib.libusb_claim_interface(h, IFACE) != 0:
        print(f"cannot claim interface {IFACE} (run as root; free the usbhid driver)",
              file=sys.stderr)
        return 1
    time.sleep(0.2)  # settle: back-to-back claim/release otherwise races the gadget

    def read_frame(timeout_ms):
        inbuf = (ctypes.c_ubyte * 512)()
        got = ctypes.c_int(0)
        rc = lib.libusb_interrupt_transfer(h, EP_IN, inbuf, 512,
                                           ctypes.byref(got), timeout_ms)
        if rc != 0:
            return None
        data = bytes(inbuf[:got.value])
        # reply ARTO frame: command stdout chunk at 0x30, NUL-terminated
        return data[0x30:].split(b"\x00", 1)[0] if len(data) > 0x30 else b""

    # The device returns a FIFO of reply frames, alternating data with empty
    # ack frames; a read TIMEOUT (None) means the FIFO is empty. Drain any
    # frames left from a previous command first (read until a timeout).
    for _ in range(400):
        if read_frame(200) is None:
            break

    frame = build_frame(args.cmd.encode())
    transferred = ctypes.c_int(0)
    buf = (ctypes.c_ubyte * len(frame)).from_buffer_copy(frame)
    rc = lib.libusb_interrupt_transfer(h, EP_OUT, buf, len(frame),
                                       ctypes.byref(transferred), args.timeout)
    print(f"OUT ep=0x{EP_OUT:02x} rc={rc} sent={transferred.value}/{len(frame)}",
          file=sys.stderr)

    # collect stdout chunks until a timeout (end of output); skip empty acks
    chunks = []
    for _ in range(600):
        body = read_frame(700)
        if body is None:
            break
        if body:
            chunks.append(body)
    out = b"".join(chunks)
    if out:
        sys.stdout.buffer.write(out.rstrip() + b"\n")
        sys.stdout.buffer.flush()
    else:
        print("(no output -- command may have run with no stdout; verify via SSH)",
              file=sys.stderr)
    lib.libusb_release_interface(h, IFACE)
    lib.libusb_close(h)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
