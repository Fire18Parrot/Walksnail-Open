#!/bin/sh
# Stage the Walksnail-Open flash images on a mounted FAT SD card.
# This script copies files only; it never writes a raw block device.
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
if [ "$#" -ne 1 ]; then
    echo "usage: $0 /path/to/mounted/sdcard" >&2
    exit 2
fi
DEST=$1
if [ ! -d "$DEST" ]; then
    echo "error: $DEST is not a directory (mount the SD card first)" >&2
    exit 1
fi

INSTALL="$ROOT/work/userapp0_walksnail-open_full.img"
RECOVERY="$ROOT/work/userapp0_stock_padded.img"
UBOOT="$ROOT/work/uboot0_v1_welcome2anddy.img"
KERNEL="$ROOT/work/gnd39/kernel_artosyn.img"
WRITER="$ROOT/flash/write-mtd.sh"
for f in "$INSTALL" "$RECOVERY" "$UBOOT" "$KERNEL" "$WRITER"; do
    if [ ! -f "$f" ]; then
        echo "error: missing $f" >&2
        exit 1
    fi
done

cd "$ROOT"
sha256sum -c flash/SHA256SUMS

cp "$INSTALL"  "$DEST/walksnail-open-userapp.img"
cp "$RECOVERY" "$DEST/stock-userapp-recovery.img"
cp "$UBOOT"    "$DEST/uboot0.img"
cp "$KERNEL"   "$DEST/kernel.img"
cp "$WRITER"   "$DEST/write-mtd.sh"
cp "$ROOT/flash/README.md" "$DEST/WALKSNAIL-OPEN-README.md"
cp "$ROOT/flash/sd-commands.txt" "$DEST/WALKSNAIL-OPEN-COMMANDS.txt"

(
    cd "$DEST"
    sha256sum walksnail-open-userapp.img stock-userapp-recovery.img \
        uboot0.img kernel.img write-mtd.sh > WALKSNAIL-OPEN-SHA256SUMS
    sha256sum -c WALKSNAIL-OPEN-SHA256SUMS
    sync
)

echo "Staged Walksnail-Open files in $DEST"
echo "Read WALKSNAIL-OPEN-README.md, and do the alpha + 39.44.18 stages first."
