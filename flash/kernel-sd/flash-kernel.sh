#!/bin/sh
# Flash the patched gnd2426 kernel from the SD card, on the goggles.
#
#   sh /record/flash-kernel.sh [/record/kernel.img] [mtd-number]
#
# Run as root (serial or SSH). The script:
#   1. locates the "kernel" MTD partition (default mtd13 on the 39 layout),
#   2. backs up the current partition to the SD card,
#   3. erases and writes the image,
#   4. reads it back and compares SHA-256.
#
# It does NOT reboot. Power-cycle only after "READBACK OK".

set -e
IMG=${1:-/record/kernel.img}
MTD=${2:-}

if [ "$(id -u)" != 0 ]; then
    echo "run as root" >&2
    exit 1
fi
[ -f "$IMG" ] || { echo "missing image: $IMG" >&2; exit 1; }

if [ -z "$MTD" ]; then
    MTD=$(awk -F: '/"kernel"/{gsub(/[^0-9]/,"",$1); print $1; exit}' /proc/mtd)
fi
[ -n "$MTD" ] || { echo "cannot find kernel partition in /proc/mtd" >&2; exit 1; }
DEV=/dev/mtd$MTD
[ -c "$DEV" ] || { echo "missing $DEV" >&2; exit 1; }

PART_HEX=$(awk -F'[: ]+' -v n="mtd$MTD" '$1==n{print $2}' /proc/mtd)
PART_SIZE=$((0x$PART_HEX))
IMG_SIZE=$(stat -c%s "$IMG")
[ "$IMG_SIZE" -le "$PART_SIZE" ] || {
    echo "image $IMG_SIZE > partition $PART_SIZE" >&2; exit 1; }

ERASE=
for e in /usr/sbin/flash_erase /sbin/flash_erase /usr/bin/flash_erase /etc/flash_erase; do
    [ -x "$e" ] && { ERASE=$e; break; }
done
[ -n "$ERASE" ] || { echo "flash_erase not found" >&2; exit 1; }

BACKUP=${BACKUP:-/record/kernel-backup-mtd$MTD.img}
echo "image   : $IMG ($IMG_SIZE bytes)"
echo "partition: $DEV (mtd$MTD, $PART_SIZE bytes)"
echo "erase   : $ERASE"
echo "backup  : $BACKUP"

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
echo "Power-cycle the goggles, then log in as root/artosyn."
echo "If it does not boot, restore the alpha OTA with the official USB recovery."
