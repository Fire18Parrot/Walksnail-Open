#!/usr/bin/env python3
"""Install the Walksnail-Open plugin layer on the goggles, and stage the 39.44.27 firmware.

Two jobs, because they are not the same kind of operation:

  plugins   Install modmenu + the base plugins into the LIVE system over the USB-root
            SSH link. No flash is written; it only adds /local/plugins and one
            reversible line in /local/shell/run.sh. Fully automated, works now.

  stage     Download + verify the 39.44.27-v1 release and lay it on an SD card for the
            goggles' own update. Flashing firmware rewrites the inactive A/B slot and
            MUST be triggered on the goggles (on-screen update, or the U-Boot/UART route
            in the release notes): the live userapp0 cannot be written from a running
            system, and a blind flash write over USB would risk a brick. This only
            prepares files.

  push-ota  Copy the staged 39.44.27 image onto the goggles' own SD card (/record) over
            SSH, so you can trigger the update from the goggles without pulling the card.
            It still does NOT start the flash; it prints how.

  fetch     Just download + verify the release assets into a directory.

Examples:
  python3 tools/goggles-flash.py plugins              # modmenu + base plugins, over USB
  python3 tools/goggles-flash.py stage /run/media/me/SDCARD
  python3 tools/goggles-flash.py stage /mnt/sd --rollback   # add the 39.44.18 rollback image
  python3 tools/goggles-flash.py fetch --dir ./fw-39.44.27

Only use it on your own goggles. Keep a UART adapter for recovery before you flash firmware.
"""
import argparse
import hashlib
import importlib.util
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
REPO = "Fire18Parrot/Walksnail-Open"
VERSION = "39.44.27"
RELEASE_TAG = f"images-{VERSION}-v1"
OTA_IMAGE = f"Avatar_Gnd_{VERSION}.img"
ROLLBACK_IMAGE = "Avatar_Gnd_99.44.18.img"       # 39.44.18, renamed to pass anti-downgrade
PLUGINS_TGZ = os.path.join(ROOT, "flash", "modmenu-sd", "plugins.tar.gz")
INSTALLER = os.path.join(ROOT, "flash", "modmenu-sd", "install-modmenu.sh")
REMOTE_DIR = "/tmp/wsflash"
# U-Boot qspi-update targets for the raw route (release notes / flash/README.md)
UBOOT_TARGETS = [
    (f"userapp0_walksnail-open_{VERSION}.img", "0x1060000", "0xD00000"),
    (f"userapp0_walksnail-open_{VERSION}.img", "0x1D60000", "0xD00000"),  # second slot
    (f"uiapp_{VERSION}.img", "0x2A60000", "0xF00000"),
    (f"a7_rtos_{VERSION}.img", "0x3960000", "0x600000"),
]

# goggles-usb-root.py gives the USB-root transport and the SSH command; reuse it.
_spec = importlib.util.spec_from_file_location("goggles_usb_root", os.path.join(HERE, "goggles-usb-root.py"))
ur = importlib.util.module_from_spec(_spec)
sys.path.insert(0, HERE)
_spec.loader.exec_module(ur)


class Stop(Exception):
    pass


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def read_sumfile(path):
    sums = {}
    with open(path) as f:
        for line in f:
            line = line.split("#", 1)[0].strip()
            if not line:
                continue
            digest, name = line.split(None, 1)
            sums[name.lstrip("*").strip()] = digest
    return sums


def verify(directory, names, sums, label="file"):
    for name in names:
        p = os.path.join(directory, name)
        if not os.path.exists(p):
            raise Stop(f"missing {label}: {name}")
        if name in sums and sha256(p) != sums[name]:
            raise Stop(f"{name} does not match its SHA-256; re-download it")


# ---- firmware: fetch / stage / push ---------------------------------------

def fetch(directory, names=None):
    """Download the release assets (and SHA256SUMS) into directory with gh, then verify."""
    os.makedirs(directory, exist_ok=True)
    if shutil.which("gh") is None:
        raise Stop("the 'gh' CLI is needed to download the release (or pass --from a local dir)")
    want = ["SHA256SUMS"] + list(names or [OTA_IMAGE])
    cmd = ["gh", "release", "download", RELEASE_TAG, "--repo", REPO, "--dir", directory, "--clobber"]
    for n in want:
        cmd += ["-p", n]
    r = subprocess.run(cmd, stderr=subprocess.PIPE, text=True)
    if r.returncode != 0:
        raise Stop(f"gh release download failed: {r.stderr.strip()}")
    sums = read_sumfile(os.path.join(directory, "SHA256SUMS"))
    verify(directory, [n for n in want if n != "SHA256SUMS"], sums, "release asset")
    return sums


def source_dir(args, names):
    """Return a directory holding the verified named assets, downloading if needed."""
    if args.from_dir:
        d = args.from_dir
        sp = os.path.join(d, "SHA256SUMS")
        sums = read_sumfile(sp) if os.path.exists(sp) else {}
        verify(d, names, sums, "asset")
        if not sums:
            print("note: no SHA256SUMS in --from dir; sizes not checked", file=sys.stderr)
        return d
    return fetch(args.dir, names) and args.dir


def stage(args):
    names = [OTA_IMAGE] + ([ROLLBACK_IMAGE] if args.rollback else [])
    src = source_dir(args, names)
    dest = args.sdcard
    if not os.path.isdir(dest):
        raise Stop(f"{dest} is not a directory (mount the SD card first)")
    stray = [f for f in os.listdir(dest)
             if f.startswith("Avatar_Gnd_") and f.endswith(".img") and f not in names]
    if stray:
        raise Stop("the SD card already has other Avatar_Gnd_*.img files; the updater picks one "
                   f"by version, so remove these first: {', '.join(stray)}")
    for n in names:
        shutil.copy2(os.path.join(src, n), os.path.join(dest, n))
    with open(os.path.join(dest, "WALKSNAIL-OPEN-39.44.27.txt"), "w") as f:
        f.write(stage_notes())
    print(f"staged on {dest}:")
    for n in names:
        print(f"  {n}")
    print("\nOn the goggles: run the normal SD update (accept the on-screen prompt, or hold the\n"
          "match/link key ~8 s until the upgrade beep). Do not power off while it writes.\n"
          "Keep a UART adapter ready; recovery for a failed write is the U-Boot console.")


def push_ota(args):
    names = [OTA_IMAGE]
    src = source_dir(args, names)
    img = os.path.join(src, OTA_IMAGE)
    host = args.host
    ensure_ssh(args)
    run_ssh(args, "mkdir -p /record 2>/dev/null; mountpoint -q /record || "
                  "{ echo 'no SD card mounted at /record' >&2; exit 1; }")
    size = os.path.getsize(img)
    print(f"copying {OTA_IMAGE} ({size} bytes) to the goggles' SD card over SSH ...")
    pipe_file(args, img, f"/record/{OTA_IMAGE}")
    got = run_ssh(args, f"sha256sum /record/{OTA_IMAGE}", capture=True).split()[0]
    if got != sha256(img):
        raise Stop("the copy on the SD card does not match; not safe to flash")
    print(f"\n{OTA_IMAGE} is on the goggles' SD card and verified.\n"
          "Trigger the update ON THE GOGGLES (on-screen update prompt, or hold the match/link\n"
          "key ~8 s). This tool does not start the flash. Don't power off while it writes.")


# ---- plugins over USB-root SSH --------------------------------------------

def ensure_ssh(args):
    """Make sure the SSH key is enrolled on the goggles (over USB HID), unless told not to."""
    if args.no_enroll:
        return
    r = subprocess.run([sys.executable, os.path.join(HERE, "goggles-usb-root.py"),
                        "enroll", "--key", args.key] + (["--serial", args.serial] if args.serial else []))
    if r.returncode != 0:
        raise Stop("could not enroll the SSH key over USB; plug in the goggles' USB and power on, "
                   "or pass --no-enroll if the key is already trusted")


def run_ssh(args, command, capture=False):
    cmd = ur.ssh_command(args.key, args.host) + [command]
    r = subprocess.run(cmd, stdout=(subprocess.PIPE if capture else None),
                       stderr=(subprocess.PIPE if capture else None), text=True)
    if r.returncode != 0:
        msg = (r.stderr or "").strip() if capture else ""
        raise Stop(f"SSH command failed ({command.split()[0]}...): {msg or 'see output above'}")
    return r.stdout if capture else ""


def pipe_file(args, local, remote):
    with open(local, "rb") as f:
        cmd = ur.ssh_command(args.key, args.host) + [f"cat > {remote}"]
        r = subprocess.run(cmd, stdin=f)
    if r.returncode != 0:
        raise Stop(f"could not copy {os.path.basename(local)} to the goggles")


def keyshim_live(args):
    """Is the shim loaded in the running fpv_grd_service? run.sh alone only affects the next boot."""
    out = run_ssh(args, "grep -q libkeyshim /proc/$(pidof fpv_grd_service)/maps && echo live || echo no",
                  capture=True)
    return out.strip() == "live"


def plugins(args):
    for p in (PLUGINS_TGZ, INSTALLER):
        if not os.path.exists(p):
            raise Stop(f"missing {p} (run from a clone of the repo)")
    sumfile = os.path.join(os.path.dirname(PLUGINS_TGZ), "SHA256SUMS.txt")
    if os.path.exists(sumfile):
        verify(os.path.dirname(PLUGINS_TGZ), ["plugins.tar.gz", "install-modmenu.sh"],
               read_sumfile(sumfile), "plugin kit file")
    ensure_ssh(args)
    print("uid:", run_ssh(args, "id", capture=True).strip())
    run_ssh(args, f"rm -rf {REMOTE_DIR}; mkdir -p {REMOTE_DIR}")
    try:
        pipe_file(args, PLUGINS_TGZ, f"{REMOTE_DIR}/plugins.tar.gz")
        pipe_file(args, INSTALLER, f"{REMOTE_DIR}/install-modmenu.sh")
        for name, want in (("plugins.tar.gz", sha256(PLUGINS_TGZ)), ("install-modmenu.sh", sha256(INSTALLER))):
            got = run_ssh(args, f"sha256sum {REMOTE_DIR}/{name}", capture=True).split()[0]
            if got != want:
                raise Stop(f"{name} arrived damaged; nothing was installed")
        print("--- installing (modmenu, webui, keyshim + base plugins) ---")
        run_ssh(args, f"sh {REMOTE_DIR}/install-modmenu.sh {REMOTE_DIR}/plugins.tar.gz")
        print("--- installed plugins ---")
        print(run_ssh(args, "/local/plugins/pluginctl list", capture=True))
    finally:
        run_ssh(args, f"rm -rf {REMOTE_DIR}")
    print("Done. Hold BACK ~1-2 s on the goggles for the on-screen menu, or open "
          f"http://{args.host}:8080/ over USB.")
    if keyshim_live(args):
        print("The keyshim is active: the stock UI does not see keys while the menu is open.")
    else:
        print("The keyshim is NOT active yet: until you switch the goggles off and on, the stock UI\n"
              "still reacts to keys while the menu is open.")


def stage_notes():
    lines = [
        f"Walksnail-Open {VERSION} for Goggles V1 / Fat Shark Dominator HD",
        "",
        "Needs a rooted V1 already on Walksnail-Open 39.44.18 (alpha kernel, patched U-Boot).",
        "",
        "SD update (recommended): with only this Avatar_Gnd_*.img on the card, run the normal",
        "update on the goggles. It writes the inactive A/B slot, so a clean power source matters;",
        "do not power off while it writes.",
        "",
        "U-Boot / UART route (raw qspi update, from the release notes):",
    ]
    for name, off, length in UBOOT_TARGETS:
        lines.append(f"  {name:38s} -> qspi update <addr> {off} {length}")
    lines += ["", f"Rollback to 39.44.18: flash {ROLLBACK_IMAGE} over SD (the 99 passes anti-downgrade).",
              "Known: head tracking needs a kernel IMU driver the V1 kernel lacks; video/menus/DVR are fine.",
              "", "Verify downloads with: sha256sum -c SHA256SUMS", ""]
    return "\n".join(lines)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="action", required=True)

    def ssh_args(p):
        p.add_argument("--host", default="192.168.3.100", help="the goggles' address (default: %(default)s)")
        p.add_argument("--key", default=ur.DEFAULT_KEY, help="SSH key (default: %(default)s)")
        p.add_argument("--serial", help="USB serial, if several goggles are connected")
        p.add_argument("--no-enroll", action="store_true", help="assume the key is already trusted")

    p = sub.add_parser("plugins", help="install modmenu + base plugins over USB root")
    ssh_args(p)

    def fw_args(p):
        p.add_argument("--dir", default=os.path.join(ROOT, f"fw-{VERSION}"),
                       help="where to download assets (default: %(default)s)")
        p.add_argument("--from", dest="from_dir", help="use already-downloaded assets in this dir")

    p = sub.add_parser("fetch", help="download + verify the release assets")
    fw_args(p)
    p = sub.add_parser("stage", help="lay the firmware on an SD card for the goggles' own update")
    p.add_argument("sdcard", help="path to the mounted SD card")
    p.add_argument("--rollback", action="store_true", help=f"also stage {ROLLBACK_IMAGE}")
    fw_args(p)
    p = sub.add_parser("push-ota", help="copy the firmware onto the goggles' SD card over SSH")
    ssh_args(p)
    fw_args(p)

    args = ap.parse_args()
    try:
        if args.action == "plugins":
            plugins(args)
        elif args.action == "fetch":
            fetch(args.dir); print(f"downloaded + verified into {args.dir}")
        elif args.action == "stage":
            stage(args)
        elif args.action == "push-ota":
            push_ota(args)
    except ur.HidAccessError as e:
        print(f"{e}\n{ur.access_help(os.path.join(HERE, '70-walksnail-goggles.rules'))}", file=sys.stderr)
        return 1
    except (Stop, ur.HidError, ur.Stop, OSError, ValueError) as e:
        print(f"stopped: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
