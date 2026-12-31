"""USB HID `ucmd` transport for Walksnail goggles (Goggles V1 and Goggles X).

The stock `test_hid_service` runs `ucmd <command>` through popen() as root. It takes one
308-byte ARTO frame on interface 2 (EP OUT 0x02, EP IN 0x83); the frame layout is in
analysis/goggles-x.md. Used by goggles-usb-root.py and goggles-hid-ucmd.py.

1d6b:0104 is a generic Linux gadget ID that many boards use, so a device is only accepted
if it also calls itself "Artosyn" / "Sirius".
"""
import ctypes
import ctypes.util
import glob
import os
import struct
import time

VID, PID, IFACE, EP_OUT, EP_IN = 0x1D6B, 0x0104, 2, 0x02, 0x83
MANUFACTURER, PRODUCT = "Artosyn", "Sirius"
FRAME_LEN = 0x134
MAX_CMD = 255          # 256-byte field; the last byte stays NUL, popen() needs it
LIBUSB_ERROR_ACCESS = -3
LIBUSB_ERROR_TIMEOUT = -7


class HidError(Exception):
    pass


class HidAccessError(HidError):
    pass


def build_frame(cmd: bytes) -> bytes:
    if len(cmd) > MAX_CMD:
        raise ValueError(f"command is {len(cmd)} bytes, the maximum is {MAX_CMD}")
    if b"\0" in cmd:
        raise ValueError("command contains a NUL byte")
    b = bytearray(FRAME_LEN)
    b[0:8] = b"\xff\x55\xff\xaaARTO"
    struct.pack_into("<I", b, 0x10, FRAME_LEN)  # total length
    b[0x14] = 1                                 # chunk count
    b[0x1C] = 1                                 # type
    b[0x24] = 3                                 # cmd id = ucmd
    b[0x26] = 0x0C                              # offset to tag: 0x24 + 0x0c = 0x30
    b[0x28] = 1
    b[0x30:0x34] = b"ucmd"
    b[0x34:0x34 + len(cmd)] = cmd
    return bytes(b)


def reply_text(frame: bytes) -> bytes:
    """Command output in one reply frame; empty for the ack frames in between."""
    return frame[0x30:].split(b"\0", 1)[0]


class _Desc(ctypes.Structure):
    _fields_ = [("bLength", ctypes.c_uint8), ("bDescriptorType", ctypes.c_uint8),
                ("bcdUSB", ctypes.c_uint16), ("bDeviceClass", ctypes.c_uint8),
                ("bDeviceSubClass", ctypes.c_uint8), ("bDeviceProtocol", ctypes.c_uint8),
                ("bMaxPacketSize0", ctypes.c_uint8), ("idVendor", ctypes.c_uint16),
                ("idProduct", ctypes.c_uint16), ("bcdDevice", ctypes.c_uint16),
                ("iManufacturer", ctypes.c_uint8), ("iProduct", ctypes.c_uint8),
                ("iSerialNumber", ctypes.c_uint8), ("bNumConfigurations", ctypes.c_uint8)]


def _load_libusb():
    names = [os.environ.get("LIBUSB"), "libusb-1.0.so.0", "libusb-1.0.so",
             ctypes.util.find_library("usb-1.0")]
    names += sorted(glob.glob("/nix/store/*libusb*/lib/libusb-1.0.so.0"), reverse=True)
    for name in filter(None, names):
        try:
            lib = ctypes.CDLL(name)
            break
        except OSError:
            continue
    else:
        raise HidError("libusb-1.0 not found (set LIBUSB=/path/to/libusb-1.0.so.0)")
    p, i, u8 = ctypes.c_void_p, ctypes.c_int, ctypes.c_uint8
    for name, res, args in [
        ("libusb_init", i, [p]), ("libusb_exit", None, [p]),
        ("libusb_get_device_list", ctypes.c_ssize_t, [p, ctypes.POINTER(ctypes.POINTER(p))]),
        ("libusb_free_device_list", None, [ctypes.POINTER(p), i]),
        ("libusb_get_device_descriptor", i, [p, ctypes.POINTER(_Desc)]),
        ("libusb_get_bus_number", u8, [p]), ("libusb_get_device_address", u8, [p]),
        ("libusb_open", i, [p, ctypes.POINTER(p)]), ("libusb_close", None, [p]),
        ("libusb_get_string_descriptor_ascii", i, [p, u8, ctypes.c_char_p, i]),
        ("libusb_set_auto_detach_kernel_driver", i, [p, i]),
        ("libusb_claim_interface", i, [p, i]), ("libusb_release_interface", i, [p, i]),
        ("libusb_interrupt_transfer", i,
         [p, u8, ctypes.POINTER(u8), i, ctypes.POINTER(i), ctypes.c_uint]),
    ]:
        f = getattr(lib, name)
        f.restype, f.argtypes = res, args
    return lib


def _sysfs_strings(bus, address):
    """Linux: device strings without needing permission to open the device."""
    def get(d, name):
        try:
            with open(os.path.join(d, name)) as f:
                return f.read().strip()
        except OSError:
            return ""
    for d in glob.glob("/sys/bus/usb/devices/*"):
        if get(d, "busnum") == str(bus) and get(d, "devnum") == str(address):
            return tuple(get(d, n) for n in ("manufacturer", "product", "serial"))
    return ("", "", "")


class Goggles:
    """One connected pair of goggles. run() executes a shell command on it as root."""

    def __init__(self, serial=None):
        self.lib, self.h, self.serial, self._n = _load_libusb(), None, None, 0
        if self.lib.libusb_init(None) != 0:
            raise HidError("libusb did not start")
        try:
            self._open(serial)
        except BaseException:
            self.close()
            raise

    def _open(self, serial):
        lib = self.lib
        devs = ctypes.POINTER(ctypes.c_void_p)()
        count = lib.libusb_get_device_list(None, ctypes.byref(devs))
        found, others = [], []
        try:
            for k in range(max(count, 0)):
                d = _Desc()
                if lib.libusb_get_device_descriptor(devs[k], ctypes.byref(d)) != 0:
                    continue
                if (d.idVendor, d.idProduct) != (VID, PID):
                    continue
                h = ctypes.c_void_p()
                rc = lib.libusb_open(devs[k], ctypes.byref(h))
                if rc == 0:
                    def text(index):
                        buf = ctypes.create_string_buffer(256)
                        n = lib.libusb_get_string_descriptor_ascii(h, index, buf, 256) if index else 0
                        return buf.raw[:n].decode("ascii", "replace") if n > 0 else ""
                    names = (text(d.iManufacturer), text(d.iProduct), text(d.iSerialNumber))
                else:
                    h = None
                    names = _sysfs_strings(lib.libusb_get_bus_number(devs[k]),
                                           lib.libusb_get_device_address(devs[k]))
                if names[:2] == (MANUFACTURER, PRODUCT) and serial in (None, names[2]):
                    found.append((h, names[2], rc))
                else:
                    others.append(" ".join(names[:2]).strip() or "unnamed device")
                    if h:
                        lib.libusb_close(h)
        finally:
            if devs:
                lib.libusb_free_device_list(devs, 1)
        if len(found) != 1:
            for h, _, _ in found:
                if h:
                    lib.libusb_close(h)
            if found:
                raise HidError("several Artosyn devices are connected, choose one with --serial: "
                               + ", ".join(s for _, s, _ in found))
            note = f" (ignored, same USB ID: {', '.join(others)})" if others else ""
            raise HidError("no goggles found on USB. Goggles on for at least 20 s? "
                           "Data cable in the internal micro-USB port?" + note)
        h, self.serial, rc = found[0]
        if rc == LIBUSB_ERROR_ACCESS:
            raise HidAccessError(f"goggles {self.serial} found, but this user may not open them")
        if rc != 0:
            raise HidError(f"goggles {self.serial} found, but opening them failed (libusb {rc})")
        self.h = h
        lib.libusb_set_auto_detach_kernel_driver(h, 1)
        rc = lib.libusb_claim_interface(h, IFACE)
        if rc != 0:
            lib.libusb_close(h)
            self.h = None
            raise HidError(f"cannot claim USB interface {IFACE} (libusb {rc})")
        time.sleep(0.2)         # back-to-back claim/release otherwise races the gadget
        while self._read(200) is not None:
            pass                # frames left over from an earlier command

    def close(self):
        if self.h:
            self.lib.libusb_release_interface(self.h, IFACE)
            self.lib.libusb_close(self.h)
            self.h = None
        if self.lib:
            self.lib.libusb_exit(None)
            self.lib = None

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def _transfer(self, ep, buf, size, timeout_ms):
        got = ctypes.c_int(0)
        rc = self.lib.libusb_interrupt_transfer(self.h, ep, buf, size, ctypes.byref(got), timeout_ms)
        return rc, got.value

    def _read(self, timeout_ms):
        """One reply frame, or None if nothing came in time."""
        buf = (ctypes.c_uint8 * 512)()
        rc, n = self._transfer(EP_IN, buf, 512, timeout_ms)
        if rc == LIBUSB_ERROR_TIMEOUT:
            return None
        if rc != 0:
            raise HidError(f"USB read failed (libusb {rc}); were the goggles unplugged?")
        return bytes(buf[:n])

    def _write(self, frame):
        rc, n = self._transfer(EP_OUT, (ctypes.c_uint8 * len(frame)).from_buffer_copy(frame),
                               len(frame), 2000)
        if rc != 0 or n != len(frame):
            raise HidError(f"USB write failed (libusb {rc}, {n} of {len(frame)} bytes)")

    @staticmethod
    def wrap(cmd, n):
        """The end mark carries the exit status and tells this reply from older ones."""
        return f"{{ {cmd}\n}} 2>&1;echo \"@{n}:$?@\"".encode()

    @classmethod
    def room(cls):
        """Longest command run() takes, in bytes."""
        return MAX_CMD - len(cls.wrap("", 9999))

    def run(self, cmd, timeout=15.0):
        """Run one shell command as root. Returns (exit status, output)."""
        self._n += 1
        self._write(build_frame(self.wrap(cmd, self._n)))
        mark, out, end = f"@{self._n}:".encode(), b"", time.monotonic() + timeout
        while time.monotonic() < end:
            frame = self._read(500)
            if frame is None:
                continue
            out += reply_text(frame)
            at = out.rfind(mark)
            if at >= 0 and b"@" in out[at + len(mark):]:
                status = out[at + len(mark):].split(b"@", 1)[0]
                if status.isdigit():
                    return int(status), out[:at].decode("utf-8", "replace")
        raise HidError(f"no complete answer within {timeout:.0f} s"
                       + (f"; so far: {out.decode('utf-8', 'replace')!r}" if out else
                          " (is test_hid_service running on the goggles?)"))


def access_help(rules_path):
    return ("Allow it once (the rule matches only Artosyn Sirius devices):\n"
            f"  sudo cp {rules_path} /etc/udev/rules.d/ && sudo udevadm control --reload && "
            "sudo udevadm trigger --subsystem-match=usb\n"
            "or run this command with sudo.")
