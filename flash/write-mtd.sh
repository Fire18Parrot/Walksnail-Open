#!/bin/sh
# Write an image to a named MTD partition, on the goggles.
#
#   sh write-mtd.sh <partition-name> <image> [mtd-number]
#
# Examples:
#   sh write-mtd.sh userapp0 walksnail-open-userapp.img
#   sh write-mtd.sh userapp1 walksnail-open-userapp.img
#   sh write-mtd.sh kernel   kernel.img
#   sh write-mtd.sh uboot0   uboot0.img
#
# Run as root (serial or SSH). The script:
#   1. locates the partition by name in /proc/mtd,
#   2. backs up the current partition to the SD card (/record),
#   3. erases and writes the image,
#   4. reads it back and compares SHA-256.
#
# It does NOT reboot. Power-cycle only after "READBACK OK".
# This is a raw partition write, so the OTA RSA signature is not involved.

set -e
NAME=${1:-}
IMG=${2:-}
MTD=${3:-}

if [ "$(id -u)" != 0 ]; then
    echo "run as root" >&2
    exit 1
fi
[ -n "$NAME" ] && [ -n "$IMG" ] || {
    echo "usage: sh write-mtd.sh <partition-name> <image> [mtd-number]" >&2
    exit 1
}
[ -f "$IMG" ] || { echo "missing image: $IMG" >&2; exit 1; }

if [ -z "$MTD" ]; then
    MTD=$(awk -F'"' -v n="$NAME" '$2 == n { x=$1; sub(/^mtd/, "", x); sub(/:.*/, "", x); print x; exit }' /proc/mtd)
fi
[ -n "$MTD" ] || { echo "cannot find partition \"$NAME\" in /proc/mtd" >&2; exit 1; }

DEV=/dev/mtd$MTD
[ -c "$DEV" ] || { echo "missing $DEV" >&2; exit 1; }

PART_HEX=$(awk -F'"' -v n="$NAME" '$2 == n { split($1, a, " "); print a[2]; exit }' /proc/mtd)
PART_SIZE=$((0x$PART_HEX))
IMG_SIZE=$(stat -c%s "$IMG")
[ "$IMG_SIZE" -le "$PART_SIZE" ] || {
    echo "image $IMG_SIZE > partition $NAME ($PART_SIZE)" >&2; exit 1; }

ERASE=
for e in /usr/sbin/flash_erase /sbin/flash_erase /usr/bin/flash_erase /etc/flash_erase; do
    [ -x "$e" ] && { ERASE=$e; break; }
done
[ -n "$ERASE" ] || { echo "flash_erase not found" >&2; exit 1; }

BACKUP=${BACKUP:-/record/$NAME-backup-mtd$MTD.img}
echo "image    : $IMG ($IMG_SIZE bytes)"
echo "partition: $NAME = $DEV (mtd$MTD, $PART_SIZE bytes)"
echo "erase    : $ERASE"
echo "backup   : $BACKUP"

echo "--- backing up current partition ---"
dd if="$DEV" of="$BACKUP" bs=4096 2>/dev/null
sync
echo "backup sha256: $(sha256sum "$BACKUP" | cut -d' ' -f1)"

echo "--- erasing ---"
"$ERASE" "$DEV" 0 0

echo "--- writing ---"
dd if="$IMG" of="$DEV" bs=4096 conv=fsync 2>/dev/null
sync

echo "--- readback ---"
BLOCKS=$(( (IMG_SIZE + 4095) / 4096 ))
GOT=$(dd if="$DEV" bs=4096 count="$BLOCKS" 2>/dev/null | sha256sum | cut -d' ' -f1)
WANT=$(sha256sum "$IMG" | cut -d' ' -f1)
echo "want: $WANT"
echo "got : $GOT"
if [ "$GOT" != "$WANT" ]; then
    echo "READBACK MISMATCH - do not reboot; restore $BACKUP" >&2
    exit 1
fi

echo "READBACK OK"
echo "Power-cycle only when all partitions are written and verified."
