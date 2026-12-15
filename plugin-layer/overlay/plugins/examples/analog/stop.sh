#!/bin/sh
# SIGTERM only: avlive then puts back the radio registers it changed. A SIGKILL would leave the
# receive LO pinned (digital video stays broken until a power-cycle), so wait instead of escalating.
for p in $(pidof avlive 2>/dev/null); do
    kill -TERM "$p" 2>/dev/null
done
i=0
while [ $i -lt 32 ] && pidof avlive >/dev/null 2>&1; do
    sleep 0.25 2>/dev/null || sleep 1
    i=$((i + 1))
done
if pidof avlive >/dev/null 2>&1; then
    echo "[analog] avlive did not exit after 8 s; left running (not killed, to keep the radio state safe)" >&2
    exit 1
fi
echo "[analog] stopped"
