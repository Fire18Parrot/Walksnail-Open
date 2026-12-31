#!/usr/bin/env python3
"""Root SSH on stock Walksnail goggles over USB: no soldering, nothing flashed.

Plug a data cable into the goggles' (V1: internal) micro-USB port and switch them on.

  goggles-usb-root.py check      read-only: root? which goggles and firmware?
  goggles-usb-root.py enroll     trust an SSH key until the next power-off
  goggles-usb-root.py persist    trust it for good (one line in /local/shell/run.sh)
  goggles-usb-root.py remove     undo persist

Then: goggles-usb-root.py ssh    (or the ssh command that enroll prints)

Only use it on your own goggles. Never software-reboot them; switch the power off and on.
"""
import argparse
import hashlib
import os
import re
import subprocess
import sys

from goggles_hid import Goggles, HidAccessError, HidError, access_help

HERE = os.path.dirname(os.path.abspath(__file__))
REMOTE = "/tmp/wsroot"
DEFAULT_KEY = os.path.expanduser("~/.ssh/walksnail_goggles_rsa")
B = "/local/usr/bin"


class Stop(Exception):
    pass


def must(g, cmd, timeout=15.0):
    status, out = g.run(cmd, timeout)
    if status != 0:
        raise Stop(f"on the goggles: {out.strip() or 'no message'} (status {status})")
    return out.strip()


def quote(data: str) -> str:
    return "'" + data.replace("'", "'\\''") + "'"


def pieces(text: str, room: int):
    """Split text so that every quoted piece fits in room bytes (text must be ASCII)."""
    out, cur, size = [], "", 2
    for c in text:
        n = 4 if c == "'" else 1
        if size + n > room:
            out.append(cur)
            cur, size = "", 2
        cur += c
        size += n
    return out + [cur] if cur else out


def upload(g, text: str, path: str):
    """Write a small ASCII file with a series of printf commands, then check its SHA-256."""
    text.encode("ascii")
    must(g, f": > {path}")
    for p in pieces(text, g.room() - len(f"printf %s  >> {path}")):
        must(g, f"printf %s {quote(p)} >> {path}")
    want, got = hashlib.sha256(text.encode()).hexdigest(), must(g, f"sha256sum {path}")[:64]
    if got != want:
        raise Stop(f"{path} arrived damaged; nothing was installed")


def identify(g):
    """Read-only. Returns (uid line, model, firmware)."""
    uid = must(g, "id")
    if not uid.startswith("uid=0"):
        raise Stop(f"answered, but not as root: {uid}")
    kind = must(g, f"for f in fpv_grd_service fpv_sky_service miniRtspServer_fpv;do [ -e {B}/$f ]&&echo $f;done;true")
    have = kind.split()
    fw = must(g, "grep -h gSDK_VERSION /etc/sdk.version /local/factory/font/sdk.version|head -n 1")
    m = re.search(r"gSDK_VERSION=(\S+)", fw)
    if "fpv_grd_service" not in have or "fpv_sky_service" in have:
        raise Stop("this is not a pair of goggles (a VTX has the same USB name)")
    return uid, "Goggles X" if "miniRtspServer_fpv" in have else "Goggles V1 or similar", m.group(1) if m else "unknown"


def public_key(path):
    if not os.path.exists(path):
        os.makedirs(os.path.dirname(os.path.abspath(path)), mode=0o700, exist_ok=True)
        print(f"making an SSH key: {path}")     # RSA: the goggles' dropbear 2019.78 has no ed25519
        subprocess.run(["ssh-keygen", "-q", "-t", "rsa", "-b", "2048", "-N", "", "-C", "walksnail-goggles",
                        "-f", path], check=True)
    r = subprocess.run(["ssh-keygen", "-y", "-f", path], check=True, stdout=subprocess.PIPE, text=True)
    f = r.stdout.split()
    if len(f) < 2 or f[0] != "ssh-rsa":
        raise Stop(f"{path} is not an RSA key; the goggles accept only RSA here")
    return f"{f[0]} {f[1]} walksnail-goggles\n"


def ssh_command(key, host):
    return ["ssh", "-i", key, "-o", "IdentitiesOnly=yes", "-o", "HostKeyAlgorithms=+ssh-rsa",
            "-o", "PubkeyAcceptedAlgorithms=+ssh-rsa", f"root@{host}"]


def setup(g, action, key=None):
    must(g, f"rm -rf {REMOTE};mkdir -m 700 {REMOTE}")
    try:
        with open(os.path.join(HERE, "goggles-sshkey.sh"), encoding="ascii") as f:
            upload(g, f.read(), f"{REMOTE}/setup.sh")
        if key:
            upload(g, key, f"{REMOTE}/key")
        print(must(g, f"sh {REMOTE}/setup.sh {action}", 30))
    finally:
        g.run(f"rm -rf {REMOTE}")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("action", choices=["check", "enroll", "persist", "remove", "ssh"])
    ap.add_argument("--key", default=DEFAULT_KEY, help="private RSA key, made if missing (default: %(default)s)")
    ap.add_argument("--host", default="192.168.3.100", help="the goggles' address for SSH")
    ap.add_argument("--serial", help="USB serial number, if several goggles are connected")
    args = ap.parse_args()
    ssh = ssh_command(args.key, args.host)
    if args.action == "ssh":
        os.execvp(ssh[0], ssh)
    try:
        with Goggles(args.serial) as g:
            uid, model, fw = identify(g)
            print(f"{model}, firmware {fw}, USB serial {g.serial}\nroot over USB works: {uid}")
            if args.action == "remove":
                setup(g, "remove")
            elif args.action != "check":
                setup(g, args.action, public_key(args.key))
                print("SSH (this PC's USB network address must be 192.168.3.1/24):\n  " + " ".join(ssh))
    except HidAccessError as e:
        print(f"{e}\n{access_help(os.path.join(HERE, '70-walksnail-goggles.rules'))}", file=sys.stderr)
        return 1
    except (HidError, Stop, ValueError, OSError, subprocess.CalledProcessError) as e:
        print(f"stopped: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
