#!/bin/sh
# Make sure a running menu is terminated and the stock UI is not left frozen.
mp=$(cat /tmp/modmenu.pid 2>/dev/null)
if [ -n "$mp" ]; then
    kill -TERM "$mp" 2>/dev/null
    sleep 1
    kill -KILL "$mp" 2>/dev/null
fi
ui=$(cat /tmp/modmenu.ui_pid 2>/dev/null)
if [ -n "$ui" ]; then
    kill -CONT "$ui" 2>/dev/null
fi
rm -f /tmp/modmenu.pid /tmp/modmenu.ui_pid
echo "[modmenu] stopped"
