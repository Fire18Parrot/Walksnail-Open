#!/bin/sh
# Build a V1-flashable (Avatar HD Goggles V1 / Dominator HD, board type 0) SD
# update from an official goggles release that no longer ships Avatar_Gnd_*.
#
#   tools/build-v1-backport.sh AvatarLite_Gnd_39.44.27.img Avatar_Gnd_39.44.18.img OUTDIR
#
# Output: OUTDIR/Avatar_Gnd_<ver>.img (OTRA v4, zero signature, valid SHA-256),
#         OUTDIR/userapp0_walksnail-open_<ver>.img (padded JFFS2, for U-Boot use),
#         OUTDIR/SHA256SUMS
#
# What goes in (see analysis/v1-backport-39.44.27.md):
#   base container : the V1 39.44.18 OTA (its rom/loader/env/partition table)
#   userapp0       : donor userapp (Lite) + V1 fixes + Walksnail-Open plugin layer
#   uiapp, a7_rtos : donor, unchanged
#   env0, optee0, dtb0 : V1 39.44.18 (what the goggles already run)
#   uboot0         : the patched V1 U-Boot (console token welcome2anddy), from
#                    $UBOOT0 (default work/uboot0_v1_welcome2anddy.img)
#   The upgrade flags must stay as in the stock OTA: libar_flash's sanity check
#   requires exactly one partition of each A/B pair (env, optee, uboot, dtb,
#   userapp) to be written, or ar_fpv_upgrade shows "No upgrade".
#   kernel         : upgrade=0 as in every 39.44.x OTA (keeps root=artosyn)
#
# Nothing here touches a device. Needs: python3 + liblzo2, python with
# `cryptography` only if you sign, jefferson, mkfs.jffs2; for the boot splash
# also rsvg-convert, Pillow, numpy and the Noto Sans Bold font.

set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
DONOR=${1:?donor OTA (e.g. AvatarLite_Gnd_39.44.27.img)}
V1BASE=${2:?V1 base OTA (Avatar_Gnd_39.44.18.img)}
OUT=${3:?output directory}
PY=${PYTHON:-python3}
JEFFERSON=${JEFFERSON:-jefferson}
MKFS=${MKFS_JFFS2:-mkfs.jffs2}
PLUGINS=${PLUGINS:-$ROOT/plugin-layer/overlay/plugins}
UBOOT0=${UBOOT0:-$ROOT/work/uboot0_v1_welcome2anddy.img}
[ -f "$UBOOT0" ] || { echo "missing patched U-Boot (set UBOOT0=, release asset uboot0-v1-welcome2anddy.img)" >&2; exit 1; }
[ "$(wc -c < "$UBOOT0")" -le $((0x80000)) ] || { echo "$UBOOT0 is larger than uboot0" >&2; exit 1; }

command -v "$JEFFERSON" >/dev/null || [ -x "$JEFFERSON" ] || { echo "missing jefferson (set JEFFERSON=)" >&2; exit 1; }
command -v "$MKFS" >/dev/null || [ -x "$MKFS" ] || { echo "missing mkfs.jffs2 (set MKFS_JFFS2=)" >&2; exit 1; }

VER=$(basename "$DONOR" | sed -n 's/.*_Gnd_\([0-9]*\.[0-9]*\.[0-9]*\)\.img$/\1/p')
[ -n "$VER" ] || { echo "cannot parse a version from $DONOR" >&2; exit 1; }
W=$OUT/build
rm -rf "$W"; mkdir -p "$W"

echo "--- extracting donor $DONOR and V1 base $V1BASE ---"
"$PY" "$ROOT/tools/otra_extract.py" "$DONOR" "$W/donor" >/dev/null
"$PY" "$ROOT/tools/otra_extract.py" "$V1BASE" "$W/v1" >/dev/null
"$JEFFERSON" -d "$W/tree" "$W/donor/userapp0.img" >/dev/null
"$JEFFERSON" -d "$W/v1tree" "$W/v1/userapp0.img" >/dev/null
[ -f "$W/tree/shell/run.sh" ] || { echo "donor userapp has no shell/run.sh" >&2; exit 1; }

echo "--- V1 fixes ---"
# 1. The donor run.sh programs an LCD bias PMIC (I2C bus 1, addr 0x3e) that the
#    Lite panel needs. V1 has dual OLEDs and no such part; drop the block so we
#    never write to whatever answers at 0x3e on a V1.
"$PY" - "$W/tree/shell/run.sh" <<'PY'
import sys, re
p = sys.argv[1]; s = open(p).read()
start = s.find("#set VPOS=6.0V VNEG=-6.0V")
if start < 0:
    print("no LCD PMIC block (ok)"); sys.exit(0)
end = s.find("yes | i2cget -f 1 0x3e 0x01\n", start)  # trailing read-back line
if end < 0:
    raise SystemExit("LCD PMIC block end not found; refusing to guess")
end += len("yes | i2cget -f 1 0x3e 0x01\n")
block = s[start:end]
assert "0x3e" in block and block.count("\n") < 25
s = s[:start] + "# (Walksnail-Open V1 backport: Lite LCD bias PMIC setup removed)\n" + s[end:]
open(p, "w").write(s)
print("removed the Lite LCD PMIC block (%d lines)" % block.count("\n"))
PY
# 2. Boot splash: the Walksnail-Open splash (tools/mk-boot-splash.py), or the
#    stock V1 logo with SPLASH=stock.
if [ "${SPLASH:-walksnail-open}" = stock ]; then
    cp "$W/v1tree/usr/bin/start_logo.yuv" "$W/tree/usr/bin/start_logo.yuv"
else
    "$PY" "$ROOT/tools/mk-boot-splash.py" "$W/tree/usr/bin/start_logo.yuv" >/dev/null
    echo "boot splash: Walksnail-Open (tools/mk-boot-splash.py)"
fi

echo "--- Walksnail-Open plugin layer ---"
mkdir -p "$W/tree/plugins"
cp -a "$PLUGINS/." "$W/tree/plugins/"
"$PY" - "$W/tree/shell/run.sh" <<'PY'
import sys
p = sys.argv[1]; s = open(p).read()
old = 'export PATH="/bin:/sbin:/usr/bin:/usr/sbin:/local/usr/bin/:."'
new = 'export PATH="/bin:/sbin:/usr/bin:/usr/sbin:/local/usr/bin/:/local/plugins:."'
if old in s and "/local/plugins:" not in s:
    s = s.replace(old, new, 1); print("added /local/plugins to PATH")
if "pluginctl boot" not in s:
    hook = ('# Walksnail-Open plugin layer: base firmware stays stock, features are sideloaded.\n'
            '# The supervisor is detached, so it survives this script\'s exit.\n'
            'if [ -x /local/plugins/pluginctl ]; then\n'
            '    /local/plugins/pluginctl boot "$BOARD_VER" "$HW_VER"\n'
            'fi\n\n')
    anchor = s.find("i2cget -f -y 0 0x58 0x0c5")
    i = s.find("\nexit\n", anchor if anchor >= 0 else 0)
    if i < 0:
        raise SystemExit("no main exit in run.sh")
    s = s[:i + 1] + hook + s[i + 1:]
    print("inserted the pluginctl boot hook")
open(p, "w").write(s)
PY
sh "$ROOT/tools/add-keyshim.sh" "$W/tree"
sh -n "$W/tree/shell/run.sh"

echo "--- userapp JFFS2 ---"
UA=$OUT/userapp0_walksnail-open_$VER.img
MKFS_JFFS2="$MKFS" sh "$ROOT/tools/mk-userapp-jffs2.sh" "$W/tree" "$UA" >/dev/null
echo "built $UA"

echo "--- OTRA container ---"
IMG=$OUT/Avatar_Gnd_$VER.img
"$PY" "$ROOT/tools/otra_build.py" "$V1BASE" "$IMG" \
    --part userapp0="$UA" --part uiapp="$W/donor/uiapp.img" --part a7_rtos="$W/donor/a7_rtos.img" \
    --part uboot0="$UBOOT0" --pad uiapp --trailer-version "$VER" \
    ${SIGN_KEY:+--sign-key "$SIGN_KEY"}

echo "--- raw partition images for the U-Boot qspi update route ---"
UI=$OUT/uiapp_$VER.img
RT=$OUT/a7_rtos_$VER.img
"$PY" - "$W/donor/uiapp.img" "$UI" $((0xf00000)) "$W/donor/a7_rtos.img" "$RT" $((0x600000)) <<'PY'
import sys
a = sys.argv[1:]
for src, dst, size in ((a[0], a[1], int(a[2])), (a[3], a[4], int(a[5]))):
    d = open(src, "rb").read()
    if len(d) > size:
        raise SystemExit(f"{src} larger than its partition")
    open(dst, "wb").write(d + b"\xff" * (size - len(d)))
PY

(cd "$OUT" && sha256sum "$(basename "$IMG")" "$(basename "$UA")" "$(basename "$UI")" "$(basename "$RT")" > SHA256SUMS && cat SHA256SUMS)
