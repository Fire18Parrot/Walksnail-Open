#!/bin/sh
# Walksnail-Open Goggles X :: /local/gxos/grd.sh — starts fpv_grd_service (stock keys/OSD)
# with the keyshim preloaded. SAFETY: if two boots in a row do not reach a healthy state
# at 45 s, the keyshim turns itself off and the service starts as stock.
#
# run.sh calls it like this (one changed line, copy in run.sh.gxos.bak):
#   ( /local/gxos/grd.sh $BOARD_VER || fpv_grd_service $BOARD_VER ) &
# If this script is missing or fails before the exec, run.sh starts the stock service.
#
# Disable without touching run.sh:  rm /local/gxos/keyshim.enabled
#   (menu: rm /local/gxos/menu.enabled · plugins: rm /local/gxos/runtime.enabled)
D=/local/gxos
LOG=/tmp/gxos-boot.log
BOARD=$1
n=$(cat "$D/keyshim.tries" 2>/dev/null)
case "$n" in ''|*[!0-9]*) n=0 ;; esac
if [ -f "$D/keyshim.enabled" ] && [ -f "$D/lib/libkeyshim.so" ] && [ "$n" -lt 2 ]; then
    echo $((n + 1)) > "$D/keyshim.tries"
    # healthy = at 45 s both the service and the stock UI are still alive
    ( sleep 45
      if pidof fpv_grd_service >/dev/null && pidof GlassesUI >/dev/null; then
          rm -f "$D/keyshim.tries"; echo "$(date) keyshim: healthy boot" >> "$LOG"
          # the menu: only with the keyshim active (it reserves the open gesture)
          [ -x "$D/menu.sh" ] && setsid "$D/menu.sh" </dev/null >/dev/null 2>&1 &
          # plugin runtime (supervisor)
          [ -x "$D/plugins.sh" ] && setsid "$D/plugins.sh" "$BOARD" </dev/null >/dev/null 2>&1 &
      fi ) &
    echo "$(date) keyshim ON (attempt $((n + 1)))" >> "$LOG"
    export LD_PRELOAD="$D/lib/libkeyshim.so"
else
    echo "$(date) keyshim OFF (enabled=$([ -f "$D/keyshim.enabled" ] && echo yes || echo no) attempts=$n)" >> "$LOG"
fi
exec fpv_grd_service "$@"
