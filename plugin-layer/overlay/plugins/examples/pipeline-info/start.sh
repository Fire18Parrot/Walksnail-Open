#!/bin/sh
# One-shot pipeline diagnostic. Exits after writing the report, so the
# manifest sets restart=0. Output is collected in the plugin log.
echo "=== pipeline-info $(date '+%Y-%m-%d %H:%M:%S') ==="
echo "board=${PLUGIN_BOARD_VER:-?} hw=${PLUGIN_HW_VER:-?} bus=${DBUS_SESSION_BUS_ADDRESS:-?}"

echo "--- kernel ---"
uname -a 2>/dev/null

echo "--- storage ---"
df -k / /local /record 2>/dev/null

echo "--- mtd ---"
cat /proc/mtd 2>/dev/null

echo "--- media devices ---"
for _d in /dev/ar_lancher /dev/ar_overlay /dev/ar_display /dev/fb0 \
          /dev/avc_encoder-0 /dev/hevc_encoder-0-sub /dev/hevc_stream-0-sub \
          /dev/cam_server /dev/remote_dvp_video_in /dev/baseband; do
    if [ -e "$_d" ]; then
        echo "present $_d"
    else
        echo "absent  $_d"
    fi
done

echo "--- baseband / usb net ---"
ls /sys/class/net 2>/dev/null
cat /proc/net/dev 2>/dev/null

echo "--- lowdelay processes ---"
ps 2>/dev/null | grep -E 'fpv_ldy|GlassesUI|fpv_grd_service|dbus-daemon|lowdelay' | grep -v grep

echo "--- lowdelay introspection ---"
if command -v gdbus >/dev/null 2>&1; then
    timeout 5 gdbus introspect --session --dest com.artosyn.lowdelay \
        --object-path /com/artosyn/lowdelay 2>&1 | head -60
    echo "--- lowdelay status ---"
    timeout 5 gdbus call --session --dest com.artosyn.lowdelay \
        --object-path /com/artosyn/lowdelay \
        --method com.artosyn.lowdelay.interface.get_status 2>&1
elif command -v dbus-send >/dev/null 2>&1; then
    echo "--- lowdelay status ---"
    timeout 5 dbus-send --session --print-reply --dest=com.artosyn.lowdelay \
        /com/artosyn/lowdelay com.artosyn.lowdelay.interface.get_status 2>&1
else
    echo "no gdbus or dbus-send available"
fi

echo "=== end pipeline-info ==="
