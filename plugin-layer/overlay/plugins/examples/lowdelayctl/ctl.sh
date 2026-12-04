#!/bin/sh
# lowdelayctl - observe and control the Artosyn lowdelay stream service.
#
#   ctl.sh status          one-shot state query
#   ctl.sh watch           poll and log state changes (foreground)
#   ctl.sh start           ask the service to start its stream
#   ctl.sh stop            ask the service to stop its stream
#   ctl.sh log <0|1>       enable/disable service logging
#
# The service is exported on the session bus at unix:path=/tmp/dbus-artosyn by
# fpv_ldy. The interface is:
#   com.artosyn.lowdelay  /com/artosyn/lowdelay  com.artosyn.lowdelay.interface
# Methods: get_status(), start_stream(), stop_stream(), set_log_state(u)

SELF_DIR=$(cd "$(dirname "$0")" 2>/dev/null && pwd)
DATA=${PLUGIN_DATA:-$SELF_DIR/../.data/lowdelayctl}
BUS=${DBUS_SESSION_BUS_ADDRESS:-unix:path=/tmp/dbus-artosyn}
DEST=com.artosyn.lowdelay
OBJ=/com/artosyn/lowdelay
IFACE=com.artosyn.lowdelay.interface

mkdir -p "$DATA" 2>/dev/null

call() {
    _method=$1
    shift
    if command -v gdbus >/dev/null 2>&1; then
        if command -v timeout >/dev/null 2>&1; then
            timeout 3 gdbus call --session --dest "$DEST" --object-path "$OBJ" \
                --method "$IFACE.$_method" "$@" 2>&1
        else
            gdbus call --session --dest "$DEST" --object-path "$OBJ" \
                --method "$IFACE.$_method" "$@" 2>&1
        fi
    elif command -v dbus-send >/dev/null 2>&1; then
        if command -v timeout >/dev/null 2>&1; then
            timeout 3 dbus-send --session --print-reply --dest="$DEST" "$OBJ" \
                "$IFACE.$_method" "$@" 2>&1
        else
            dbus-send --session --print-reply --dest="$DEST" "$OBJ" \
                "$IFACE.$_method" "$@" 2>&1
        fi
    else
        echo "no gdbus or dbus-send on this system" >&2
        return 127
    fi
}

log_action() {
    printf '%s %s\n' "$(date '+%Y-%m-%d %H:%M:%S')" "$*" >> "$DATA/actions.log" 2>/dev/null
}

cmd_status() {
    echo "bus: $BUS"
    call get_status
}

cmd_start() {
    log_action "start_stream requested"
    echo "requesting start_stream (this can interrupt the live video pipeline)"
    call start_stream
}

cmd_stop() {
    log_action "stop_stream requested"
    echo "requesting stop_stream"
    call stop_stream
}

cmd_log() {
    _v=${1:-}
    case "$_v" in
        0|1) ;;
        *) echo "usage: ctl.sh log <0|1>" >&2; return 1 ;;
    esac
    if command -v dbus-send >/dev/null 2>&1 && ! command -v gdbus >/dev/null 2>&1; then
        call set_log_state "uint32:$_v"
    else
        call set_log_state "$_v"
    fi
}

cmd_watch() {
    _last=
    echo "watching $IFACE on $BUS (pid $$)"
    while :; do
        # shellcheck disable=SC2086
        _out=$(call get_status 2>&1)
        if [ "$_out" != "$_last" ]; then
            printf '%s status %s\n' "$(date '+%Y-%m-%d %H:%M:%S')" "$_out"
            printf '%s\n' "$_out" > "$DATA/state" 2>/dev/null
            _last=$_out
        fi
        sleep 2
    done
}

case "${1:-status}" in
    status) cmd_status ;;
    watch)  cmd_watch ;;
    start)  cmd_start ;;
    stop)   cmd_stop ;;
    log)    shift; cmd_log "$@" ;;
    *) echo "usage: ctl.sh [status|watch|start|stop|log <0|1>]" >&2; exit 1 ;;
esac
