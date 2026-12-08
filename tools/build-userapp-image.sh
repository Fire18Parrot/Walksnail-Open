#!/bin/sh
# Build the Walksnail-Open 39.44.18 userapp JFFS2 image from an official OTA.
#
#   tools/build-userapp-image.sh Avatar_Gnd_39.44.18.img [out.img]
#
# Default output: work/userapp0_walksnail-open_full.img
#
# Requires:
#   - python3 and tools/otra_extract.py
#   - jefferson (JFFS2 extractor); default work/venv/bin/jefferson
#   - mkfs.jffs2 (mtd-utils); default work/tools/mtd/usr/bin/mkfs.jffs2
#
# The script extracts userapp0.img from the OTA, extracts the JFFS2 tree,
# overlays plugin-layer/overlay/plugins, inserts the pluginctl boot hook into
# shell/run.sh, preloads the keyshim into fpv_grd_service, and calls
# tools/mk-userapp-jffs2.sh.

set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
OTA=${1:-}
OUT=${2:-$ROOT/work/userapp0_walksnail-open_full.img}
JEFFERSON=${JEFFERSON:-$ROOT/work/venv/bin/jefferson}
MKFS=${MKFS_JFFS2:-$ROOT/work/tools/mtd/usr/bin/mkfs.jffs2}
BUILD=${BUILD_DIR:-$ROOT/work/build-userapp}

[ -n "$OTA" ] && [ -f "$OTA" ] || {
    echo "usage: $0 Avatar_Gnd_39.44.18.img [out.img]" >&2
    exit 2
}
[ -x "$JEFFERSON" ] || { echo "missing jefferson: $JEFFERSON (set JEFFERSON=...)" >&2; exit 1; }
[ -x "$MKFS" ] || { echo "missing mkfs.jffs2: $MKFS (set MKFS_JFFS2=...)" >&2; exit 1; }

echo "--- extracting $OTA ---"
rm -rf "$BUILD/extracted"
mkdir -p "$BUILD/extracted"
python3 "$ROOT/tools/otra_extract.py" "$OTA" "$BUILD/extracted"
[ -f "$BUILD/extracted/userapp0.img" ] || {
    echo "missing userapp0.img in $BUILD/extracted" >&2; exit 1; }

echo "--- extracting stock userapp JFFS2 ---"
rm -rf "$BUILD/tree"
"$JEFFERSON" "$BUILD/extracted/userapp0.img" -d "$BUILD/tree"
[ -f "$BUILD/tree/shell/run.sh" ] || {
    echo "missing shell/run.sh in the extracted tree" >&2; exit 1; }

echo "--- overlaying the plugin layer ---"
mkdir -p "$BUILD/tree/plugins"
cp -a "$ROOT/plugin-layer/overlay/plugins/." "$BUILD/tree/plugins/"

echo "--- inserting the pluginctl boot hook ---"
python3 - "$BUILD/tree/shell/run.sh" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()

old_path = 'export PATH="/bin:/sbin:/usr/bin:/usr/sbin:/local/usr/bin/:."'
new_path = 'export PATH="/bin:/sbin:/usr/bin:/usr/sbin:/local/usr/bin/:/local/plugins:."'
if old_path in s and "/local/plugins:" not in s:
    s = s.replace(old_path, new_path, 1)
    print("added /local/plugins to PATH")

if "pluginctl boot" in s:
    print("hook already present")
else:
    hook = ('# Walksnail-Open plugin layer: base firmware stays stock, features are sideloaded.\n'
            '# The supervisor is detached, so it survives this script\'s exit.\n'
            'if [ -x /local/plugins/pluginctl ]; then\n'
            '    /local/plugins/pluginctl boot "$BOARD_VER" "$HW_VER"\n'
            'fi\n\n')
    # Insert before the first normal exit after the main board setup
    # (not the early "exit 0" clean-system branch).
    anchor = s.find("i2cget -f -y 0 0x58 0x0c5")
    i = s.find("\nexit\n", anchor if anchor >= 0 else 0)
    if i < 0:
        i = s.rfind("\nexit")
    if i < 0:
        raise SystemExit("no exit line in shell/run.sh")
    s = s[:i + 1] + hook + s[i + 1:]
    open(p, "w").write(s)
    print("hook inserted before the main exit")
PY

echo "--- enabling the keyshim preload for fpv_grd_service ---"
sh "$ROOT/plugin-layer/overlay/plugins/keyshim/patch-runsh.sh" "$BUILD/tree/shell/run.sh"

echo "--- building the padded JFFS2 ---"
MKFS_JFFS2="$MKFS" "$ROOT/tools/mk-userapp-jffs2.sh" "$BUILD/tree" "$OUT"

echo "built $OUT"
