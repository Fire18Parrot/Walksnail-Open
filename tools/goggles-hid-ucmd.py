#!/usr/bin/env python3
"""Run one root command on Walksnail goggles over USB HID (`ucmd`).

Works on the stock Goggles X; the V1 ships the identical service. The default command is
the read-only `id`. Anything given with --cmd runs as ROOT on the goggles. For SSH access
use goggles-usb-root.py. Frame layout: goggles_hid.py and analysis/goggles-x.md.

  python3 tools/goggles-hid-ucmd.py                    # id
  python3 tools/goggles-hid-ucmd.py --cmd 'uname -a'
"""
import argparse
import os
import sys

from goggles_hid import Goggles, HidAccessError, HidError, access_help


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--cmd", default="id", help="shell command to run as root (default: id)")
    ap.add_argument("--timeout", type=float, default=15, help="seconds to wait for the end")
    ap.add_argument("--serial", help="USB serial number, if several goggles are connected")
    args = ap.parse_args()
    try:
        with Goggles(args.serial) as g:
            status, out = g.run(args.cmd, args.timeout)
    except HidAccessError as e:
        rules = os.path.join(os.path.dirname(os.path.abspath(__file__)), "70-walksnail-goggles.rules")
        print(f"{e}\n{access_help(rules)}", file=sys.stderr)
        return 1
    except (HidError, ValueError) as e:
        print(e, file=sys.stderr)
        return 1
    sys.stdout.write(out)
    return status


if __name__ == "__main__":
    raise SystemExit(main())
