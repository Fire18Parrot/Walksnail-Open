#!/bin/sh
# Periodic system health snapshot.
#
# Logs one compact line per interval. The supervisor rotates the log at 1 MiB,
# so keep the default interval sane (60 s). Override with PLUGIN_INTERVAL.

INTERVAL=${PLUGIN_INTERVAL:-60}
case "$INTERVAL" in ''|*[!0-9]*) INTERVAL=60 ;; esac
DATA=${PLUGIN_DATA:-/tmp}
mkdir -p "$DATA" 2>/dev/null

snapshot() {
    _up=$(cut -d' ' -f1 /proc/uptime 2>/dev/null | cut -d. -f1)
    _load=$(cut -d' ' -f1-3 /proc/loadavg 2>/dev/null)
    _mem=$(awk '
        /^MemTotal:/{t=$2}
        /^MemAvailable:/{a=$2}
        END{if (t>0) printf "%d%%", (t-a)*100/t; else printf "?"}' /proc/meminfo 2>/dev/null)
    _local=$(df -k /local 2>/dev/null | awk 'NR==2{printf "%d/%dMB", $4/1024, $2/1024}')
    _record=$(df -k /record 2>/dev/null | awk 'NR==2{printf "%d/%dMB", $4/1024, $2/1024}')
    _th=
    for _z in /sys/class/thermal/thermal_zone*/temp; do
        [ -r "$_z" ] || continue
        _t=$(cat "$_z" 2>/dev/null)
        case "$_t" in ''|*[!0-9-]*) continue ;; esac
        _th="$_th$(basename "$(dirname "$_z")")=$((_t / 1000))C "
    done
    [ -n "$_th" ] || _th=none
    _usb=none
    for _n in /sys/class/net/usb*; do
        [ -e "$_n" ] || continue
        _usb="$(basename "$_n"):$(cat "$_n/operstate" 2>/dev/null)"
        break
    done
    _rtos=no
    [ -e /dev/ar_lancher ] && _rtos=yes
    _gui=no
    [ -e /tmp/gui_load_ok_flag ] && _gui=yes
    printf 'up=%ss load=%s mem=%s local_free=%s record_free=%s rtos=%s gui=%s usb=%s thermal=%s' \
        "${_up:-?}" "${_load:-?}" "${_mem:-?}" "${_local:-n/a}" "${_record:-n/a}" \
        "$_rtos" "$_gui" "$_usb" "$_th"
}

echo "syswatch started (interval=${INTERVAL}s)"
while :; do
    echo "$(date '+%Y-%m-%d %H:%M:%S') $(snapshot)"
    sleep "$INTERVAL"
done
