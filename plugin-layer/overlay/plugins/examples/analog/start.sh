#!/bin/sh
# Analog video: run avlive in the foreground until stopped (stop.sh / pluginctl stop).
# Settings, optional: /record/analog/args.txt, one line "PIN SIGN [DRAW ...]" (see tools/analog/avlive.c).
# Default: VTX 5917 MHz, receive LO 10 MHz above it.
# The program runs from the SD card (/record/plugins/bin/avlive) to save internal flash;
# a copy in the plugin's own bin/ is used if the SD one is missing.
# Never at boot: "pluginctl start" also enables autostart, so a power-cycle while this runs would
# start it again before the stock UI and radio are up. Start it by hand (mod menu) instead.
UP=$(cut -d. -f1 /proc/uptime)
if [ "$UP" -lt 90 ]; then echo "[analog] not starting during boot (uptime ${UP}s); start it from the mod menu" >&2; exit 0; fi
BIN=${PLUGIN_SD:-/record}/plugins/bin/avlive
# Mode: /record/analog/mode containing "stack" runs the motion-compensated stacker (avlive-stack,
# work/rtos-exp/pktcap/avlive.c with AVLIVE_STACK=1); anything else, or no file, the plain picture.
MODE=$(head -n 1 /record/analog/mode 2>/dev/null)
if [ "$MODE" = stack ] && [ -x "${PLUGIN_SD:-/record}/plugins/bin/avlive-stack" ]; then
    BIN=${PLUGIN_SD:-/record}/plugins/bin/avlive-stack; export AVLIVE_STACK=1
fi
[ -x "$BIN" ] || BIN=$PLUGIN_DIR/bin/avlive
[ -x "$BIN" ] || { echo "[analog] avlive not found: copy it to the SD card as /record/plugins/bin/avlive" >&2; exit 1; }
ADIR=/record/analog
PIN=0xcdcccc62; SIGN=-1; EXTRA=   # 5928.0 MHz: upper filter edge, most detail in the 2026-12-19 tuned sweep
if [ -f "$ADIR/args.txt" ]; then
    # shellcheck disable=SC2046
    set -- $(head -n 1 "$ADIR/args.txt")
    [ -n "${1:-}" ] && PIN=$1
    [ -n "${2:-}" ] && SIGN=$2
    [ $# -gt 2 ] && { shift 2; EXTRA="$*"; }
fi
if pidof bbsweep iqprobe >/dev/null 2>&1; then
    echo "[analog] another radio tool is running; not starting" >&2
    exit 1
fi
echo "[analog] mode=${MODE:-plain} bin=$BIN pin=$PIN sign=$SIGN extra=$EXTRA"
# Restart the baseband first. After the radio firmware has run for a while (or after an earlier avlive
# session) it stops applying the receive-frequency word, so avlive would run untuned and only see a VTX
# leaking in at close range. A fresh baseband applies the pin (measured 2026-12-19: gain 118-128 tuned vs
# 175 far; at 5500 MHz no picture after a restart, the same picture as on the slope without one).
if [ "${ANALOG_NO_BBRESTART:-0}" != 1 ] && [ -x /local/usr/bin/rtcmd ]; then
    /local/usr/bin/rtcmd stop_bb; sleep 1; /local/usr/bin/rtcmd start_bb; sleep 2
fi
# 24 h run time; SIGTERM makes avlive restore the radio registers and exit.
# shellcheck disable=SC2086
exec "$BIN" "$PIN" "$SIGN" 86400 $EXTRA
