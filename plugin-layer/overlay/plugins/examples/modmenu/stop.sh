#!/bin/sh
# Stop the daemon cleanly. If the menu is open it restores the saved UI buffers.
mp=$(cat /tmp/modmenu.pid 2>/dev/null)
if [ -n "$mp" ]; then
    kill -TERM "$mp" 2>/dev/null
    sleep 1
    kill -KILL "$mp" 2>/dev/null
fi
rm -f /tmp/modmenu.pid
echo "[modmenu] stopped"
