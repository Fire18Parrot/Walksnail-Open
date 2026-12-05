#!/bin/bash
# Build a 39-userland initramfs for SD boot: overlays the extracted 39 userapp
# onto the kernel's built-in initramfs and runs its own boot script.
# No flash is touched; the stock kernel's built-in rootfs provides /lib, /etc.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=$ROOT/work/walksnail-open-39
USBBOOT=$ROOT/work/usb-boot39
CPIO=$USBBOOT/walksnail-open39.cpio
IMG=$USBBOOT/walksnail-open39-initrd.img

[ -d "$ROOT/work/fs/userapp" ] || { echo "missing work/fs/userapp" >&2; exit 1; }
[ -f "$ROOT/work/gnd39/a7_rtos.img" ] || { echo "missing work/gnd39/a7_rtos.img" >&2; exit 1; }
mkdir -p "$USBBOOT"

rm -rf "$OUT"
mkdir -p "$OUT"/local "$OUT"/mod "$OUT"/gui "$OUT"/bin "$OUT"/proc "$OUT"/sys \
         "$OUT"/dev "$OUT"/tmp "$OUT"/run "$OUT"/mnt

# 39 application tree -> /local (what the vendor mounts from flash)
cp -a "$ROOT/work/fs/userapp/." "$OUT/local/"
chmod 755 "$OUT"/local/plugins/pluginctl "$OUT"/local/plugins/supervisor.sh 2>/dev/null || true

# kernel modules -> /mod (vendor initramfs mounts a partition here; we ship them)
cp -a "$ROOT/work/fs/userapp/mod/." "$OUT/mod/"

# Qt UI payload -> /gui (off by default: 512 MB RAM can't hold initramfs + Qt)
if [ "${WITH_GUI:-0}" = 1 ] && [ -d "$ROOT/work/fs/uiapp" ]; then
    cp -a "$ROOT/work/fs/uiapp/." "$OUT/gui/"
fi

# the *39* a7_rtos image: prefer a copy on the SD card, fall back to the
# embedded one (our flash still holds the alpha RTOS).
cp -f "$ROOT/work/gnd39/a7_rtos.img" "$OUT/local/a7_rtos.img"
cp -f "$ROOT/work/gnd39/a7_rtos.img" "$USBBOOT/a7_rtos.img"
# run.sh normally does `boot_assist /dev/$2`; load the 39 RTOS file instead
sed -i 's#/dev/\$2#/local/a7_rtos.img#g' "$OUT/local/shell/run.sh"
# prefer /mnt/sd/a7_rtos.img (SD card) if present, else the embedded copy
python3 - "$OUT/local/shell/run.sh" <<'PY3'
import sys
p=sys.argv[1]; s=open(p).read()
s=s.replace('boot_assist /local/a7_rtos.img',
            'RTOS_IMG=/mnt/sd/a7_rtos.img; [ -f "$RTOS_IMG" ] || RTOS_IMG=/local/a7_rtos.img; boot_assist $RTOS_IMG')
open(p,'w').write(s)
PY3

# disable the firmware auto-update / upgrade-fail beeper (Walksnail-Open requirement)
sed -i 's#^/local/shell/upgrade_state_check.sh &.*#\# [walksnail-open] upgrade_state_check disabled#' "$OUT/local/shell/run.sh"
if [ -f "$OUT/local/shell/start_fb.sh" ]; then
  sed -i 's#^[[:space:]]*/tmp/ar_fpv_upgrade#\# &#' "$OUT/local/shell/start_fb.sh"
fi

# known-good static busybox for the init script
cp "$ROOT/work/sky_extracted/initramfs/bin/busybox" "$OUT/bin/busybox"
chmod 755 "$OUT/bin/busybox"

cat > "$OUT/walksnail-open-init" <<'EOF'
#!/bin/busybox sh
/bin/busybox --install -s /bin 2>/dev/null
export PATH=/bin:/sbin:/usr/bin:/usr/sbin:/local/usr/bin:/local/plugins:.
mount -t proc     none /proc 2>/dev/null
mount -t sysfs    none /sys  2>/dev/null
mount -t devtmpfs none /dev  2>/dev/null
mount -t tmpfs    none /tmp  2>/dev/null
mount -t tmpfs    none /run  2>/dev/null
export LD_LIBRARY_PATH=/lib:/usr/lib:/local/usr/lib
export DBUS_SESSION_BUS_ADDRESS=unix:path=/tmp/dbus-artosyn

echo
echo "==========================================================="
echo "  Walksnail-Open 39 test  --  39 userapp from SD card"
echo "  kernel: $(uname -a 2>/dev/null)"
echo "==========================================================="
echo
mkdir -p /mnt/sd
mount -t vfat /dev/mmcblk0p1 /mnt/sd 2>/dev/null && echo "[walksnail-open] SD mounted at /mnt/sd"

# load the modules the vendor rcS would (rpc_fs creates /dev/ar_lancher, etc.)
# NOTE: do NOT load optee.ko/tee.ko here -- optee_smccc_smc faults (MON mode)
# when booted under the alpha SPL/OP-TEE with the 39 kernel.
for m in arc4 gf128mul ghash-generic seqiv ccm ctr gcm arotp ar_pvs rpc_fs rtc-da9063; do
  [ -f /mod/$m.ko ] && insmod /mod/$m.ko 2>/dev/null && echo "[walksnail-open] insmod $m"
done
echo "[walksnail-open] modules ready"

if [ -x /local/shell/run.sh ]; then
    echo "[walksnail-open] running /local/shell/run.sh (39 userapp boot)"
    sh /local/shell/run.sh
    echo "[walksnail-open] run.sh returned"
else
    echo "[walksnail-open] /local/shell/run.sh missing!"
fi
echo "[walksnail-open] dropping to root shell"
exec /bin/sh
EOF
chmod 755 "$OUT/walksnail-open-init"

cd "$OUT"
find . -print0 | cpio --null -o -H newc --owner root:root 2>/dev/null > "$CPIO"
"$ROOT/work/venv/bin/python" "$ROOT/tools/mkuimage.py" "$CPIO" "$IMG" \
    --type 3 --comp 0 --os 5 --arch 2 \
    --load 0x85000000 --entry 0x85000000 --name Walksnail-Open39-initrd >/dev/null
echo "built $IMG ($(stat -c%s "$IMG") bytes; cpio $(stat -c%s "$CPIO") bytes)"
du -sh "$OUT/local" "$OUT/gui" "$OUT/mod"
