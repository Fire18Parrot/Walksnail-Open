#!/bin/bash
# Build a custom initramfs (cpio.gz) that boots the stock AR9201 kernel with
# OUR userland: a static busybox, the OpenSnail plugin layer, and a root shell.
#
# Booted via U-Boot from the SD card (no flash writes):
#   setenv bootargs console=ttyS0,115200,earlyprintk loglevel=1,quiet ddr_type=4 \
#     ddr_freq=2133 ddr_width=32 mem=0x20000000@0x80000000 mtdparts=...
#   fatload mmc 0:1 0x83000000 kernel.img
#   fatload mmc 0:1 0x85000000 opensnail-initrd.gz
#   fatload mmc 0:1 0x83800000 dtb.img
#   bootm 0x83000000 0x85000000 0x83800000
#
# An external initrd is unpacked on top of the kernel's built-in initramfs, so
# our /init (and any file we ship) overrides the vendor's.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SKY=$ROOT/work/sky_extracted/initramfs
OUT=$ROOT/work/opensnail-initramfs
USBBOOT=$ROOT/work/usb-boot
IMG=$USBBOOT/opensnail-initrd.gz

[ -f "$SKY/bin/busybox" ] || { echo "missing $SKY/bin/busybox" >&2; exit 1; }

rm -rf "$OUT"
mkdir -p "$OUT"/bin "$OUT"/sbin "$OUT"/dev "$OUT"/proc "$OUT"/sys \
         "$OUT"/tmp "$OUT"/mnt "$OUT"/etc "$OUT"/plugins "$OUT"/root

cp "$SKY/bin/busybox" "$OUT/bin/busybox"
chmod 755 "$OUT/bin/busybox"

# OpenSnail plugin layer
if [ -d "$ROOT/plugin-layer/overlay/plugins" ]; then
    cp -a "$ROOT/plugin-layer/overlay/plugins/." "$OUT/plugins/"
    chmod 755 "$OUT"/plugins/pluginctl "$OUT"/plugins/supervisor.sh 2>/dev/null || true
fi

cat > "$OUT/init" <<'EOF'
#!/bin/busybox sh
/bin/busybox --install -s /bin 2>/dev/null
export PATH=/bin:/sbin
mount -t proc     none /proc 2>/dev/null
mount -t sysfs    none /sys  2>/dev/null
mount -t devtmpfs none /dev  2>/dev/null
mount -t tmpfs    none /tmp  2>/dev/null

echo
echo "==========================================================="
echo "  OpenSnail custom initramfs  --  booted from SD card"
echo "  kernel: $(uname -a 2>/dev/null)"
echo "==========================================================="
echo

mkdir -p /mnt/sd
mount -t vfat /dev/mmcblk0p1 /mnt/sd 2>/dev/null && echo "[opensnail] SD mounted at /mnt/sd"

if [ -x /plugins/pluginctl ]; then
    echo "[opensnail] starting plugin layer (/plugins)"
    sh /plugins/supervisor.sh >/tmp/opensnail-plugins.log 2>&1 &
    echo "[opensnail] plugin log: /tmp/opensnail-plugins.log"
fi

echo "[opensnail] dropping to root shell"
exec /bin/sh
EOF
chmod 755 "$OUT/init"
# A uniquely-named copy, selected at boot with `rdinit=/opensnail-init`, so we
# run even if the built-in initramfs supplies its own /init (which it does).
cp "$OUT/init" "$OUT/opensnail-init"

cd "$OUT"
find . -print0 | cpio --null -o -H newc --owner root:root 2>/dev/null | gzip -9 > "$IMG"
echo "built $IMG ($(stat -c%s "$IMG") bytes)"
echo "--- contents ---"
find . | sort | head -40
