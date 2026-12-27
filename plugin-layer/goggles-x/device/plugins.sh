#!/bin/sh
# Walksnail-Open Goggles X :: /local/gxos/plugins.sh — starts the plugin supervisor (pluginctl boot).
# grd.sh launches it once the boot is healthy.
# SAFETY: if the stock UI dies after the plugins start on two boots in a row, they stop
# starting by themselves.   Disable by hand:  rm /local/gxos/runtime.enabled
D=/local/gxos
LOG=/tmp/gxos-boot.log
[ -f "$D/runtime.enabled" ] && [ -x "$D/pluginctl" ] || { echo "$(date) plugins OFF (not enabled)" >> "$LOG"; exit 0; }
n=$(cat "$D/runtime.tries" 2>/dev/null)
case "$n" in ''|*[!0-9]*) n=0 ;; esac
[ "$n" -lt 2 ] || { echo "$(date) plugins OFF (disabled after $n failed boots)" >> "$LOG"; exit 0; }
echo $((n + 1)) > "$D/runtime.tries"
ui=$(pidof GlassesUI)
echo "$(date) plugins: $("$D/pluginctl" boot "$1" 2>&1 | tail -n 1)" >> "$LOG"
sleep 30
if [ -n "$ui" ] && [ "$(pidof GlassesUI)" = "$ui" ]; then
    rm -f "$D/runtime.tries"; echo "$(date) plugins: stock UI stable" >> "$LOG"
fi
