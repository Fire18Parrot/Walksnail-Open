#!/bin/sh
# gwatch.sh down|up|loop [HOST]: PC-side goggles watchdog.
#   loop: run forever, alert on every crash and every recovery (for the desktop).
#   down: return when the goggles stop answering (3 missed pings in a row, 1 s apart): desktop alert + sound.
#   up:   return when they answer again (after a power-cycle): desktop notice.
# Pings only; nothing is sent to the goggles.
M=${1:-down}; H=${2:-192.168.3.100}; SND=/usr/share/sounds/freedesktop/stereo
alive() { ping -c1 -W1 "$H" >/dev/null 2>&1; }
if [ "$M" = loop ]; then
  while :; do "$0" down "$H"; "$0" up "$H"; done
elif [ "$M" = down ]; then
  miss=0
  while :; do
    if alive; then miss=0; else miss=$((miss + 1)); fi
    if [ $miss -ge 3 ]; then
      echo "$(date +%T) goggles DOWN (no reply from $H)"
      notify-send -u critical -a "Goggles watchdog" "Goggles crashed" "No reply from $H. Power-cycle them." 2>/dev/null
      paplay $SND/alarm-clock-elapsed.oga 2>/dev/null &
      exit 1
    fi
    sleep 1
  done
else
  until alive; do sleep 2; done
  echo "$(date +%T) goggles UP"
  notify-send -a "Goggles watchdog" "Goggles back up" "$H answers again." 2>/dev/null
  paplay $SND/complete.oga 2>/dev/null &
  exit 0
fi
