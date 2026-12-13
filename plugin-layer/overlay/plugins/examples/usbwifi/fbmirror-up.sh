#!/bin/sh
# fbmirror-up.sh -- make sure the /dev/fb0 -> MJPEG/HTTP mirror is running.
#
# The goggles' own WebUI owns port 8080, so the mirror listens on 8088.
# Camera: http://<goggles-ip>:8088/          (HTML page, live MJPEG)
#         http://<goggles-ip>:8088/frame.jpg (single JPEG)
#
# The binary lives on the SD card (/record) because /local is nearly full.
# Overrides: FBMIRROR_BIN, FBMIRROR_PORT, FBMIRROR_FPS, FBMIRROR_QUALITY,
#            FBMIRROR_SCALE (2 = 640x360, 1 = 1280x720 but only ~2 fps).

BIN=${FBMIRROR_BIN:-/record/fbmirror/fbmirror}
PORT=${FBMIRROR_PORT:-8088}
FPS=${FBMIRROR_FPS:-10}
QUALITY=${FBMIRROR_QUALITY:-70}
SCALE=${FBMIRROR_SCALE:-2}
LOG=/record/fbmirror/fbmirror.log

[ -x "$BIN" ] || exit 0
pidof fbmirror >/dev/null 2>&1 && exit 0

mkdir -p /record/fbmirror
nohup "$BIN" -p "$PORT" -r "$FPS" -q "$QUALITY" -s "$SCALE" >>"$LOG" 2>&1 </dev/null &
exit 0
