#!/bin/sh
# One-shot system report. Writes the plugin log and $PLUGIN_DATA/report.txt.
# restart=0 in the manifest, so the supervisor does not loop it.

DATA=${PLUGIN_DATA:-/tmp}
mkdir -p "$DATA" 2>/dev/null
REPORT=$DATA/report.txt
: > "$REPORT" 2>/dev/null

out() {
    printf '%s\n' "$*" | tee -a "$REPORT" 2>/dev/null
}

out "=== Walksnail-Open boot report $(date '+%Y-%m-%d %H:%M:%S') ==="
out "id=$PLUGIN_ID board=${PLUGIN_BOARD_VER:-?} hw=${PLUGIN_HW_VER:-?} api=$PLUGIN_API"

out "--- kernel ---"
out "$(uname -a 2>/dev/null)"
out "cmdline: $(cat /proc/cmdline 2>/dev/null)"

out "--- mtd ---"
cat /proc/mtd 2>/dev/null | while IFS= read -r l; do out "$l"; done

out "--- mounts / space ---"
df -k / /local /record 2>/dev/null | while IFS= read -r l; do out "$l"; done

out "--- devices ---"
for d in /dev/ar_lancher /dev/ar_overlay /dev/ar_display /dev/fb0 \
         /dev/baseband /dev/avc_encoder-0 /dev/hevc_encoder-0-sub \
         /dev/cam_server /dev/mmcblk0p1; do
    if [ -e "$d" ]; then out "present $d"; else out "absent  $d"; fi
done

out "--- modules ---"
lsmod 2>/dev/null | while IFS= read -r l; do out "$l"; done

out "--- thermal ---"
for z in /sys/class/thermal/thermal_zone*/temp; do
    [ -r "$z" ] || continue
    t=$(cat "$z" 2>/dev/null)
    out "$(basename "$(dirname "$z")")=$((t / 1000))C"
done

out "--- network ---"
ls /sys/class/net 2>/dev/null | while IFS= read -r n; do
    out "$n state=$(cat "/sys/class/net/$n/operstate" 2>/dev/null)"
done
if command -v ip >/dev/null 2>&1; then
    ip -4 -o addr show 2>/dev/null | while IFS= read -r l; do out "$l"; done
fi

out "--- lowdelay ---"
if command -v gdbus >/dev/null 2>&1; then
    timeout 5 gdbus call --session --dest com.artosyn.lowdelay \
        --object-path /com/artosyn/lowdelay \
        --method com.artosyn.lowdelay.interface.get_status 2>&1 | while IFS= read -r l; do out "$l"; done
else
    out "gdbus not available"
fi

out "--- plugins ---"
"$PLUGIN_DIR/../pluginctl" list 2>/dev/null | while IFS= read -r l; do out "$l"; done

out "=== end report ==="
