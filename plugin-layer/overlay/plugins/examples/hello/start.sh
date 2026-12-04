#!/bin/sh
# Contract: stay in the foreground (or exec your daemon) so the supervisor
# can track this PID. stdout/stderr already go to the plugin log.
echo "[hello] start id=$PLUGIN_ID board=$PLUGIN_BOARD_VER hw=$PLUGIN_HW_VER"
echo "[hello] data=$PLUGIN_DATA log=$PLUGIN_LOG"
i=0
while :; do
    i=$((i + 1))
    echo "[hello] tick $i $(date '+%Y-%m-%d %H:%M:%S')"
    sleep 10
done
