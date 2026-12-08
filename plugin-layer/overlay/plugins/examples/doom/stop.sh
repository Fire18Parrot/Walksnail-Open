#!/bin/sh
# SIGTERM makes the game quit its loop and restore the saved framebuffer and
# release the key grab; escalate only if it hangs.
for p in $(pidof doom 2>/dev/null); do
    kill -TERM "$p" 2>/dev/null
done
i=0
while [ $i -lt 20 ] && pidof doom >/dev/null 2>&1; do
    sleep 0.25 2>/dev/null || sleep 1
    i=$((i + 1))
done
for p in $(pidof doom 2>/dev/null); do
    kill -KILL "$p" 2>/dev/null
done
rm -f /tmp/keygrab
echo "[doom] stopped"
