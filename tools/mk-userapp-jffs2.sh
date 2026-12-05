#!/bin/sh
# Build the JFFS2 image for the `userapp` partition (mounted at /local).
#
#   tools/mk-userapp-jffs2.sh [tree] [out.jffs2]
#
# Default input:  work/fs/userapp   (stock 39.44.18 tree + plugin layer)
# Default output: work/walksnail-open-userapp.jffs2
#
# This only writes under work/. Flashing is a separate, approved step; see
# flash/README.md. The image is padded to the partition size so a raw `qspi
# write` cannot run past userapp0/userapp1.

set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SRC=${1:-$ROOT/work/fs/userapp}
OUT=${2:-$ROOT/work/walksnail-open-userapp.jffs2}
MKFS=${MKFS_JFFS2:-$ROOT/work/tools/mtd/usr/bin/mkfs.jffs2}
SIZE=$((0xd00000))          # 13 MiB, userapp0/userapp1 partition size
ERASE=$((0x10000))          # 64 KiB erase block

[ -d "$SRC" ] || { echo "missing input tree: $SRC" >&2; exit 1; }
[ -x "$MKFS" ] || { echo "missing mkfs.jffs2: $MKFS" >&2; exit 1; }

TMP=$(mktemp -d /tmp/walksnail-open-userapp.XXXXXX) || exit 1
trap 'rm -rf "$TMP"' EXIT HUP INT TERM

# Copy the tree so runtime state created by host testing never ships.
cp -a "$SRC/." "$TMP/"
rm -rf "$TMP/plugins/.state" "$TMP/plugins/.data" "$TMP/plugins/.cache"
rm -rf "$TMP/log" "$TMP/run"

"$MKFS" -e "$ERASE" -U --pad="$SIZE" -d "$TMP" -o "$OUT"

ACTUAL=$(stat -c%s "$OUT")
if [ "$ACTUAL" -ne "$SIZE" ]; then
    echo "ERROR: image is $ACTUAL bytes, expected $SIZE (content does not fit)" >&2
    echo "       reduce the tree; see docs/plugin-api.md section 11" >&2
    rm -f "$OUT"
    exit 1
fi

echo "built $OUT ($ACTUAL bytes)"
sha256sum "$OUT"
