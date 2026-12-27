#!/bin/sh
# Walksnail-Open Goggles X :: /local/gxos/menu.sh — starts the menu (gxmenu) over the stock UI.
# grd.sh launches it once the boot is healthy and ONLY while the keyshim is active: without
# it the open gesture (long UP) would also reach the stock UI, which on the X opens the
# hidden IR-sensor calibration page.
#
# SAFETY: if the stock UI dies after the menu starts on two boots in a row, the menu stops
# starting by itself.   Disable by hand:  rm /local/gxos/menu.enabled
D=/local/gxos
LOG=/tmp/gxos-boot.log
[ -f "$D/menu.enabled" ] && [ -x "$D/bin/gxmenu" ] || { echo "$(date) menu OFF (not enabled)" >> "$LOG"; exit 0; }
n=$(cat "$D/menu.tries" 2>/dev/null)
case "$n" in ''|*[!0-9]*) n=0 ;; esac
[ "$n" -lt 2 ] || { echo "$(date) menu OFF (disabled after $n failed boots)" >> "$LOG"; exit 0; }
echo $((n + 1)) > "$D/menu.tries"

export LD_LIBRARY_PATH=/lib:/usr/lib:/local/usr/lib
export QT_QWS_FONTDIR=/tmp/font
export DBUS_SESSION_BUS_ADDRESS=unix:path=/tmp/dbus-artosyn
[ -f "$D/menu.conf" ] && . "$D/menu.conf"     # GXMENU_STYLE=, GXMENU_TRIGGER=
export GXMENU_STYLE GXMENU_TRIGGER
export GXOS_PLUGINS=$D/plugins GXOS_PLUGINCTL=$D/pluginctl

ui=$(pidof GlassesUI)
( sleep 30
  if [ -n "$ui" ] && [ "$(pidof GlassesUI)" = "$ui" ]; then
      rm -f "$D/menu.tries"; echo "$(date) menu: stock UI stable" >> "$LOG"
  fi ) &

# restart the menu if it dies, at most 3 times per boot
i=0
while [ $i -lt 3 ] && [ "$(pidof GlassesUI)" = "$ui" ]; do
    echo "$(date) menu ON (launch $((i + 1)))" >> "$LOG"
    "$D/bin/gxmenu" >> /tmp/gxmenu.log 2>&1
    rc=$?
    echo "$(date) menu exited rc=$rc" >> "$LOG"
    i=$((i + 1)); sleep 3
done
