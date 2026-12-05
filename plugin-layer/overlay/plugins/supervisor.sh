#!/bin/sh
# Walksnail-Open plugin supervisor.
# Started once at boot by `pluginctl boot`; reconciles enabled plugins,
# restarts crashed ones with backoff, and scans the SD card for new archives.

SELF=$(readlink -f "$0" 2>/dev/null || echo "$0")
SELF_DIR=$(cd "$(dirname "$SELF")" && pwd)
. "$SELF_DIR/lib.sh"

plugin_dirs_init

# Singleton lock. The lock is held for the lifetime of the process.
exec 9>"$RUN_DIR/supervisor.lock"
if command -v flock >/dev/null 2>&1; then
    flock -n 9 || exit 0
fi

printf '%s\n' "$$" > "$RUN_DIR/supervisor.pid"
trap 'rm -f "$RUN_DIR/supervisor.pid"; exit 0' HUP INT TERM
plugin_load_board
plugin_log_msg "supervisor started pid=$$ board=${PLUGIN_BOARD_VER:-?} hw=${PLUGIN_HW_VER:-?}"

_last_sd=0

reconcile() {
    _now=$(date +%s)

    for _id in $(plugin_ids_ordered); do
        _pid=$(plugin_pid "$_id")

        if [ -n "$_pid" ]; then
            # A plugin that stays up for a minute resets its restart budget.
            _started=$(cat "$STATE_DIR/$_id.started_at" 2>/dev/null || echo 0)
            if [ "$_started" -gt 0 ] && [ $((_now - _started)) -gt 60 ]; then
                rm -f "$STATE_DIR/$_id.restarts"
            fi
            _sf=$(cat "$RUN_DIR/$_id.status" 2>/dev/null || echo "")
            [ "$_sf" = "running" ] || plugin_set_status "$_id" running
            continue
        fi

        # No live process. If a pid file remains, the plugin exited.
        if [ -f "$RUN_DIR/$_id.pid" ]; then
            _old=$(cat "$RUN_DIR/$_id.pid" 2>/dev/null)
            rm -f "$RUN_DIR/$_id.pid"
            wait "$_old" 2>/dev/null
            if plugin_intentional_stop "$_id"; then
                plugin_set_status "$_id" stopped
                continue
            fi

            _rc=$(cat "$STATE_DIR/$_id.restarts" 2>/dev/null || echo 0)
            case "$_rc" in ''|*[!0-9]*) _rc=0 ;; esac
            _rc=$((_rc + 1))
            printf '%s\n' "$_rc" > "$STATE_DIR/$_id.restarts"

            _restart=$(plugin_get "$_id" restart 1)
            _max=$(plugin_get "$_id" max_restarts 0)
            case "$_max" in ''|*[!0-9]*) _max=0 ;; esac

            if [ "$_restart" = "1" ] && { [ "$_max" = "0" ] || [ "$_rc" -le "$_max" ]; }; then
                _delay=$(plugin_get "$_id" restart_delay 5)
                case "$_delay" in ''|*[!0-9]*) _delay=5 ;; esac
                printf '%s\n' "$((_now + _delay))" > "$STATE_DIR/$_id.retry_at"
                plugin_set_status "$_id" backoff
                plugin_log_msg "plugin $_id exited; restart $_rc in ${_delay}s"
            else
                plugin_set_status "$_id" exited
                plugin_log_msg "plugin $_id exited; not restarting (restart=$_restart max=$_max)"
            fi
            continue
        fi

        plugin_enabled "$_id" || continue
        plugin_intentional_stop "$_id" && continue

        _retry=$(cat "$STATE_DIR/$_id.retry_at" 2>/dev/null || echo 0)
        case "$_retry" in ''|*[!0-9]*) _retry=0 ;; esac
        if [ "$_now" -lt "$_retry" ]; then
            continue
        fi
        rm -f "$STATE_DIR/$_id.retry_at"

        plugin_start "$_id"
        case "$?" in
            0) ;;
            2) ;;
            *) plugin_set_status "$_id" failed; plugin_log_msg "plugin $_id failed to start" ;;
        esac
    done
}

while :; do
    control_lock
    reconcile
    _now=$(date +%s)
    if [ $((_now - _last_sd)) -ge "$SD_SCAN_INTERVAL" ]; then
        plugin_scan_sd
        _last_sd=$_now
    fi
    control_unlock
    sleep "$SUPERVISOR_INTERVAL"
done
