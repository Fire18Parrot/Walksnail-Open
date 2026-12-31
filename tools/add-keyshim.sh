#!/bin/sh
# Put the key shim into an extracted userapp tree and enable it in shell/run.sh.
#
#   tools/add-keyshim.sh TREE
#
# libkeyshim.so is not in git as a file (*.so is ignored), so a plain copy of the plugin
# layer lacks it. Take the one from the checksummed SD kit. Any failure stops the build:
# the 39.44.27-v1 release (up to v3) shipped without the shim because nothing checked.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
TREE=${1:?extracted userapp tree}
KIT=$ROOT/flash/modmenu-sd
LIB=$TREE/plugins/keyshim/lib/libkeyshim.so

(cd "$KIT" && grep ' plugins.tar.gz$' SHA256SUMS.txt | sha256sum -c - >/dev/null)
mkdir -p "$(dirname "$LIB")"
tar xzOf "$KIT/plugins.tar.gz" plugins/keyshim/lib/libkeyshim.so > "$LIB"
[ -s "$LIB" ] || { echo "no libkeyshim.so in the SD kit" >&2; exit 1; }
chmod 755 "$LIB"
sh "$ROOT/plugin-layer/overlay/plugins/keyshim/patch-runsh.sh" "$TREE/shell/run.sh"
grep -q '^LD_PRELOAD=/local/plugins/keyshim/lib/libkeyshim.so fpv_grd_service ' "$TREE/shell/run.sh" || {
    echo "keyshim is not enabled in run.sh" >&2; exit 1; }
