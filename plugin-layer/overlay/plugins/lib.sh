#!/bin/sh
# Walksnail-Open plugin layer - common library.
# Target: BusyBox ash / POSIX sh on the Avatar HD Goggles V1 (AR9201, glibc 2.21).
# No bashisms, no jq, no python.

PLUGIN_API_VERSION=1

# Resolve a path even when the caller is a symlink.
plugin_resolve() {
    _p=$1
    if command -v readlink >/dev/null 2>&1; then
        _r=$(readlink -f "$_p" 2>/dev/null) && _p=$_r
    fi
    printf '%s\n' "$_p"
}

# Callers normally set SELF_DIR before sourcing. This fallback keeps the
# library usable from an interactive shell too.
: "${SELF_DIR:=$(cd "$(dirname "$(plugin_resolve "$0")")" 2>/dev/null && pwd)}"
: "${PLUGIN_ROOT:=$(cd "$SELF_DIR/.." 2>/dev/null && pwd)}"
: "${PLUGINS_DIR:=$PLUGIN_ROOT/plugins}"
: "${STATE_DIR:=$PLUGINS_DIR/.state}"
: "${DATA_DIR:=$PLUGINS_DIR/.data}"
: "${CACHE_DIR:=$PLUGINS_DIR/.cache}"
: "${RUN_DIR:=$PLUGIN_ROOT/run/plugins}"
: "${LOG_DIR:=$PLUGIN_ROOT/log/plugins}"
: "${SD_PLUGIN_DIR:=/record/plugins}"
: "${SD_SCRIPT_DIR:=$SD_PLUGIN_DIR/scripts}"
: "${SUPERVISOR_INTERVAL:=5}"
: "${SD_SCAN_INTERVAL:=60}"

plugin_dirs_init() {
    mkdir -p "$STATE_DIR" "$DATA_DIR" "$CACHE_DIR" "$RUN_DIR" "$LOG_DIR" 2>/dev/null
}

plugin_log_msg() {
    if [ -n "$LOG_DIR" ] && [ -d "$LOG_DIR" ]; then
        printf '%s %s\n' "$(date '+%Y-%m-%d %H:%M:%S')" "$*" >> "$LOG_DIR/supervisor.log" 2>/dev/null
    else
        printf '%s\n' "$*" >&2
    fi
}

plugin_valid_id() {
    case "$1" in
        ''|.|..|*[!A-Za-z0-9._-]*) return 1 ;;
    esac
    return 0
}

plugin_ids() {
    for _d in "$PLUGINS_DIR"/*; do
        [ -f "$_d/plugin.conf" ] || continue
        basename "$_d"
    done
}

# Plugin ids sorted by the manifest `order` key (default 50), then by id.
# The supervisor uses this so dependencies start in a predictable order.
plugin_ids_ordered() {
    for _d in "$PLUGINS_DIR"/*; do
        [ -f "$_d/plugin.conf" ] || continue
        _o=$(manifest_get "$_d/plugin.conf" order)
        case "$_o" in ''|*[!0-9]*) _o=50 ;; esac
        printf '%03d %s\n' "$_o" "$(basename "$_d")"
    done | sort | while read -r _o _id; do
        printf '%s\n' "$_id"
    done
}

plugin_manifest() {
    printf '%s/%s/plugin.conf' "$PLUGINS_DIR" "$1"
}

manifest_get() {
    # manifest_get <file> <key>
    [ -f "$1" ] || return 0
    sed -n "s/^[[:space:]]*$2[[:space:]]*=[[:space:]]*//p" "$1" 2>/dev/null \
        | head -n 1 \
        | sed 's/[[:space:]]*$//' \
        | sed 's/^"//; s/"$//' \
        | sed "s/^'//; s/'$//" \
        | tr -d '\r'
}

plugin_get() {
    # plugin_get <id> <key> [default]
    _v=$(manifest_get "$(plugin_manifest "$1")" "$2")
    if [ -z "$_v" ] && [ $# -ge 3 ]; then
        _v=$3
    fi
    printf '%s' "$_v"
}

plugin_enabled() {
    [ -f "$STATE_DIR/$1.enabled" ] && [ ! -f "$STATE_DIR/$1.disabled" ]
}

plugin_intentional_stop() {
    [ -f "$STATE_DIR/$1.stopped" ]
}

plugin_set_status() {
    printf '%s\n' "$2" > "$RUN_DIR/$1.status" 2>/dev/null
}

plugin_status() {
    _s=stopped
    [ -f "$RUN_DIR/$1.status" ] && _s=$(cat "$RUN_DIR/$1.status")
    case "$_s" in
        starting)
            [ -n "$(plugin_pid "$1")" ] && _s=running || _s=stopped
            ;;
        waiting)
            [ -n "$(plugin_pid "$1")" ] && _s=running
            ;;
        running)
            # A stale pid file must not report a dead plugin as running.
            [ -n "$(plugin_pid "$1")" ] || _s=stopped
            ;;
    esac
    printf '%s\n' "$_s"
}

plugin_pid() {
    [ -f "$RUN_DIR/$1.pid" ] || return 0
    _p=$(cat "$RUN_DIR/$1.pid" 2>/dev/null)
    case "$_p" in
        ''|*[!0-9]*) return 0 ;;
    esac
    if kill -0 "$_p" 2>/dev/null; then
        printf '%s' "$_p"
    fi
}

plugin_running() {
    [ -n "$(plugin_pid "$1")" ]
}

plugin_rotate_log() {
    _l=$LOG_DIR/$1.log
    [ -f "$_l" ] || return 0
    _s=$(wc -c < "$_l" 2>/dev/null || echo 0)
    if [ "$_s" -gt 1048576 ]; then
        mv -f "$_l" "$_l.1" 2>/dev/null
    fi
}

# Export the documented environment for a plugin. Call from a subshell.
plugin_env() {
    PLUGIN_ID=$1
    PLUGIN_DIR=$PLUGINS_DIR/$1
    PLUGIN_DATA=$DATA_DIR/$1
    PLUGIN_LOG=$LOG_DIR/$1.log
    PLUGIN_RUN=$RUN_DIR/$1
    PLUGIN_STATE=$STATE_DIR
    PLUGIN_ROOT=$PLUGIN_ROOT
    PLUGIN_API=$PLUGIN_API_VERSION
    PLUGIN_SD=${PLUGIN_SD:-/record}
    PLUGIN_TMP=${PLUGIN_TMP:-/tmp}
    PLUGIN_BOARD_VER=${PLUGIN_BOARD_VER:-}
    PLUGIN_HW_VER=${PLUGIN_HW_VER:-}
    # The stock session bus lives on a Unix socket, not the default address.
    # Exporting it here means `pluginctl start` from SSH behaves like boot.
    DBUS_SESSION_BUS_ADDRESS=${DBUS_SESSION_BUS_ADDRESS:-unix:path=/tmp/dbus-artosyn}
    export PLUGIN_ID PLUGIN_DIR PLUGIN_DATA PLUGIN_LOG PLUGIN_RUN PLUGIN_STATE
    export PLUGIN_ROOT PLUGIN_API PLUGIN_SD PLUGIN_TMP PLUGIN_BOARD_VER PLUGIN_HW_VER
    export DBUS_SESSION_BUS_ADDRESS
    PATH=$PLUGIN_DIR/bin:$PLUGIN_ROOT/usr/bin:/usr/bin:/bin:/usr/sbin:/sbin
    LD_LIBRARY_PATH=$PLUGIN_DIR/lib:$PLUGIN_ROOT/usr/lib:/usr/lib:/lib
    export PATH LD_LIBRARY_PATH
}

plugin_load_board() {
    if [ -f "$RUN_DIR/board.env" ]; then
        . "$RUN_DIR/board.env"
    fi
    export PLUGIN_BOARD_VER PLUGIN_HW_VER
}

# Start a plugin in the foreground contract: start.sh must exec its daemon or
# stay in the foreground. The recorded PID is therefore the plugin itself.
plugin_start() {
    _id=$1
    plugin_valid_id "$_id" || { plugin_log_msg "start: invalid id '$_id'"; return 1; }
    _dir=$PLUGINS_DIR/$_id
    [ -f "$_dir/plugin.conf" ] || { plugin_log_msg "start $_id: missing plugin.conf"; return 1; }
    if plugin_running "$_id"; then
        return 0
    fi
    rm -f "$STATE_DIR/$_id.stopped"

    # Optional dependencies: comma or space separated plugin ids. A plugin
    # whose dependency is not running stays in `waiting` and is retried by the
    # supervisor instead of being started twice.
    _deps=$(plugin_get "$_id" depends "")
    if [ -n "$_deps" ]; then
        _oldifs=$IFS
        IFS=', '
        for _dep in $_deps; do
            [ -n "$_dep" ] || continue
            if ! plugin_running "$_dep"; then
                IFS=$_oldifs
                plugin_set_status "$_id" waiting
                plugin_log_msg "start $_id: waiting for dependency $_dep"
                return 2
            fi
        done
        IFS=$_oldifs
    fi

    _wait=$(plugin_get "$_id" wait_for "")
    if [ -n "$_wait" ]; then
        _oldifs=$IFS
        IFS=:
        _missing=
        for _p in $_wait; do
            [ -e "$_p" ] || _missing="$_missing $_p"
        done
        IFS=$_oldifs
        if [ -n "$_missing" ]; then
            _started=$(cat "$STATE_DIR/$_id.wait_start" 2>/dev/null || echo 0)
            _now=$(date +%s)
            if [ "$_started" = 0 ]; then
                _started=$_now
                echo "$_started" > "$STATE_DIR/$_id.wait_start"
            fi
            _to=$(plugin_get "$_id" wait_timeout 30)
            if [ $((_now - _started)) -lt "$_to" ]; then
                plugin_set_status "$_id" waiting
                return 2
            fi
            plugin_log_msg "start $_id: wait_for timeout ($_missing), starting anyway"
        fi
    fi

    plugin_rotate_log "$_id"
    mkdir -p "$DATA_DIR/$_id" "$RUN_DIR/$_id"
    plugin_log_msg "starting $_id version=$(plugin_get "$_id" version ?)"

    (
        plugin_env "$_id"
        cd "$PLUGIN_DIR" || exit 1
        if [ -x "$PLUGIN_DIR/start.sh" ]; then
            exec "$PLUGIN_DIR/start.sh"
        else
            exec sh "$PLUGIN_DIR/start.sh"
        fi
    ) 8>&- 9>&- >> "$LOG_DIR/$_id.log" 2>&1 &

    _pid=$!
    printf '%s\n' "$_pid" > "$RUN_DIR/$_id.pid"
    date +%s > "$STATE_DIR/$_id.started_at"
    rm -f "$STATE_DIR/$_id.wait_start"
    plugin_set_status "$_id" starting
    plugin_log_msg "started $_id pid=$_pid"
    return 0
}

plugin_stop() {
    _id=$1
    plugin_valid_id "$_id" || return 1
    _pid=$(plugin_pid "$_id")
    _timeout=$(plugin_get "$_id" stop_timeout 5)

    if [ -z "$_pid" ]; then
        rm -f "$RUN_DIR/$_id.pid"
        plugin_set_status "$_id" stopped
        touch "$STATE_DIR/$_id.stopped"
        return 0
    fi

    plugin_set_status "$_id" stopping
    if [ -x "$PLUGINS_DIR/$_id/stop.sh" ]; then
        (
            plugin_env "$_id"
            cd "$PLUGIN_DIR" || exit 0
            ./stop.sh
        ) 8>&- 9>&- >> "$LOG_DIR/$_id.log" 2>&1
    fi

    kill -TERM "$_pid" 2>/dev/null
    _i=0
    while kill -0 "$_pid" 2>/dev/null && [ "$_i" -lt "$_timeout" ]; do
        sleep 1
        _i=$((_i + 1))
    done
    if kill -0 "$_pid" 2>/dev/null; then
        plugin_log_msg "stop $_id: killing pid=$_pid"
        kill -KILL "$_pid" 2>/dev/null
        sleep 1
    fi
    wait "$_pid" 2>/dev/null

    rm -f "$RUN_DIR/$_id.pid"
    plugin_set_status "$_id" stopped
    touch "$STATE_DIR/$_id.stopped"
    plugin_log_msg "stopped $_id"
}

# Install a plugin from a directory or a .tar/.tar.gz/.tgz archive.
# Options: --force (replace existing), --enable (enable after install).
plugin_install() {
    _src=$1
    shift
    _force=0
    _enable=0
    for _a in "$@"; do
        case "$_a" in
            --force) _force=1 ;;
            --enable) _enable=1 ;;
            *) printf 'install: unknown option %s\n' "$_a" >&2; return 1 ;;
        esac
    done
    [ -e "$_src" ] || { printf 'install: %s not found\n' "$_src" >&2; return 1; }

    plugin_dirs_init
    _tmp=$(mktemp -d "$CACHE_DIR/install.XXXXXX") || return 1
    trap 'rm -rf "$_tmp"' EXIT HUP INT TERM

    if [ -d "$_src" ]; then
        cp -a "$_src/." "$_tmp/" || { printf 'install: copy failed\n' >&2; return 1; }
    else
        case "$_src" in
            *.tar.gz|*.tgz) gzip -dc "$_src" | tar xf - -C "$_tmp" || return 1 ;;
            *.tar) tar xf "$_src" -C "$_tmp" || return 1 ;;
            *) printf 'install: unsupported archive (use .tar.gz/.tgz/.tar)\n' >&2; return 1 ;;
        esac
    fi

    _base=$_tmp
    if [ ! -f "$_base/plugin.conf" ]; then
        _found=
        for _d in "$_tmp"/*; do
            [ -f "$_d/plugin.conf" ] || continue
            if [ -n "$_found" ]; then
                printf 'install: more than one plugin directory in archive\n' >&2
                return 1
            fi
            _found=$_d
        done
        [ -n "$_found" ] || { printf 'install: plugin.conf not found\n' >&2; return 1; }
        _base=$_found
    fi

    _id=$(manifest_get "$_base/plugin.conf" id)
    [ -n "$_id" ] || _id=$(basename "$_base")
    plugin_valid_id "$_id" || { printf 'install: invalid plugin id %s\n' "$_id" >&2; return 1; }

    _api=$(manifest_get "$_base/plugin.conf" api)
    [ -n "$_api" ] || _api=1
    case "$_api" in
        ''|*[!0-9]*) printf 'install: invalid api %s\n' "$_api" >&2; return 1 ;;
    esac
    [ "$_api" -le "$PLUGIN_API_VERSION" ] || {
        printf 'install: plugin API %s newer than supported %s\n' "$_api" "$PLUGIN_API_VERSION" >&2
        return 1
    }

    _arch=$(manifest_get "$_base/plugin.conf" arch)
    case "$_arch" in
        ''|any|arm|armhf) ;;
        *) printf 'install: unsupported arch %s (target is armhf)\n' "$_arch" >&2; return 1 ;;
    esac

    if [ -d "$PLUGINS_DIR/$_id" ] && [ "$_force" != 1 ]; then
        printf 'install: %s already installed (use --force to replace)\n' "$_id" >&2
        return 1
    fi

    _ver=$(manifest_get "$_base/plugin.conf" version)
    [ -n "$_ver" ] || _ver=0

    if [ -d "$PLUGINS_DIR/$_id" ]; then
        plugin_stop "$_id" >/dev/null 2>&1
        rm -rf "$PLUGINS_DIR/$_id"
    fi
    mkdir -p "$PLUGINS_DIR/$_id"
    cp -a "$_base/." "$PLUGINS_DIR/$_id/" || return 1
    chmod +x "$PLUGINS_DIR/$_id/start.sh" 2>/dev/null
    chmod +x "$PLUGINS_DIR/$_id/stop.sh" 2>/dev/null

    printf '%s\n' "$_ver" > "$STATE_DIR/$_id.installed"
    if [ "$_enable" = 1 ]; then
        touch "$STATE_DIR/$_id.enabled"
        rm -f "$STATE_DIR/$_id.disabled" "$STATE_DIR/$_id.stopped"
    elif [ "$(manifest_get "$PLUGINS_DIR/$_id/plugin.conf" autostart)" = 1 ]; then
        [ -f "$STATE_DIR/$_id.disabled" ] || touch "$STATE_DIR/$_id.enabled"
        rm -f "$STATE_DIR/$_id.stopped"
    fi

    plugin_log_msg "installed $_id version=$_ver"
    printf 'installed %s %s\n' "$_id" "$_ver"
    rm -rf "$_tmp"
    trap - EXIT HUP INT TERM
}

plugin_remove() {
    _id=$1
    _purge=0
    [ "${2:-}" = "--purge" ] && _purge=1
    plugin_valid_id "$_id" || { printf 'remove: invalid id\n' >&2; return 1; }
    [ -d "$PLUGINS_DIR/$_id" ] || { printf 'remove: %s not installed\n' "$_id" >&2; return 1; }
    plugin_stop "$_id" >/dev/null 2>&1
    rm -rf "$PLUGINS_DIR/$_id"
    rm -f "$STATE_DIR/$_id".* "$RUN_DIR/$_id".* 2>/dev/null
    [ "$_purge" = 1 ] && rm -rf "$DATA_DIR/$_id"
    plugin_log_msg "removed $_id purge=$_purge"
    printf 'removed %s\n' "$_id"
}

# Install archives from the SD card. Archives already seen (same sha256) are
# skipped. A plugin with autostart=1 is enabled unless explicitly disabled.
plugin_scan_sd() {
    [ -d "$SD_PLUGIN_DIR" ] || return 0
    for _a in "$SD_PLUGIN_DIR"/*.tar.gz "$SD_PLUGIN_DIR"/*.tgz "$SD_PLUGIN_DIR"/*.tar; do
        [ -f "$_a" ] || continue
        _h=$(sha256sum "$_a" 2>/dev/null | cut -d' ' -f1)
        [ -n "$_h" ] || continue
        _name=$(basename "$_a")
        _marker=$STATE_DIR/.sideload.$(printf '%s' "$_name" | tr -c 'A-Za-z0-9._-' '_')
        if [ -f "$_marker" ] && [ "$(cat "$_marker" 2>/dev/null)" = "$_h" ]; then
            continue
        fi
        plugin_log_msg "sideload: installing $_name"
        if plugin_install "$_a" --force >> "$LOG_DIR/supervisor.log" 2>&1; then
            printf '%s\n' "$_h" > "$_marker"
            plugin_log_msg "sideload: installed $_name"
        else
            plugin_log_msg "sideload: failed $_name"
        fi
    done
    plugin_scan_sd_scripts
}

# Run loose scripts dropped on the SD card as root. Each *.sh in
# $SD_SCRIPT_DIR is run once per content (sha256), tracked by a marker, so a
# re-inserted card does not re-run an unchanged script. This auto-run is
# opt-in: it does nothing unless an "ENABLE" marker file sits next to the
# scripts (or PLUGIN_SD_SCRIPTS=1 is set), so an arbitrary card cannot execute
# code as root just by being inserted. Scripts run with the same PLUGIN_*
# environment a plugin gets (PLUGIN_SD, PLUGIN_BOARD_VER, etc.).
plugin_scan_sd_scripts() {
    [ -d "$SD_SCRIPT_DIR" ] || return 0
    if [ "${PLUGIN_SD_SCRIPTS:-0}" != 1 ] && [ ! -f "$SD_SCRIPT_DIR/ENABLE" ]; then
        return 0
    fi
    for _s in "$SD_SCRIPT_DIR"/*.sh; do
        [ -f "$_s" ] || continue
        _h=$(sha256sum "$_s" 2>/dev/null | cut -d' ' -f1)
        [ -n "$_h" ] || continue
        _name=$(basename "$_s")
        _marker=$STATE_DIR/.sdscript.$(printf '%s' "$_name" | tr -c 'A-Za-z0-9._-' '_')
        if [ -f "$_marker" ] && [ "$(cat "$_marker" 2>/dev/null)" = "$_h" ]; then
            continue
        fi
        plugin_log_msg "sdscript: running $_name"
        PLUGIN_SD=${PLUGIN_SD:-/record} \
        PLUGIN_SD_SCRIPT_DIR=$SD_SCRIPT_DIR \
        PLUGIN_BOARD_VER=${PLUGIN_BOARD_VER:-} \
        PLUGIN_HW_VER=${PLUGIN_HW_VER:-} \
            sh "$_s" >> "$LOG_DIR/sdscript.$_name.log" 2>&1
        _rc=$?
        printf '%s\n' "$_h" > "$_marker"
        plugin_log_msg "sdscript: $_name exited rc=$_rc"
    done
}

plugin_boot() {
    _board=${1:-}
    _hw=${2:-}
    plugin_dirs_init
    if [ -n "$_board" ] || [ -n "$_hw" ]; then
        printf 'PLUGIN_BOARD_VER=%s\nPLUGIN_HW_VER=%s\n' "$_board" "$_hw" > "$RUN_DIR/board.env"
    fi
    plugin_load_board
    plugin_scan_sd

    if [ -f "$RUN_DIR/supervisor.pid" ]; then
        _sp=$(cat "$RUN_DIR/supervisor.pid" 2>/dev/null)
        case "$_sp" in
            ''|*[!0-9]*) ;;
            # the pid file lives on flash and survives reboots: only trust it if that pid really is
            # the supervisor (after a reboot the number often belongs to some other process)
            *) if kill -0 "$_sp" 2>/dev/null && grep -q supervisor.sh "/proc/$_sp/cmdline" 2>/dev/null; then
                   printf 'plugin supervisor already running (pid %s)\n' "$_sp"
                   return 0
               fi ;;
        esac
    fi

    if command -v setsid >/dev/null 2>&1; then
        setsid "$SELF_DIR/supervisor.sh" >> "$LOG_DIR/supervisor.log" 2>&1 &
    else
        nohup "$SELF_DIR/supervisor.sh" >> "$LOG_DIR/supervisor.log" 2>&1 &
    fi
    printf 'plugin supervisor started\n'
}

plugin_doctor() {
    printf 'plugin root: %s\n' "$PLUGIN_ROOT"
    for _d in "$PLUGINS_DIR" "$STATE_DIR" "$DATA_DIR" "$RUN_DIR" "$LOG_DIR"; do
        if [ -d "$_d" ]; then printf 'ok    %s\n' "$_d"; else printf 'miss  %s\n' "$_d"; fi
    done
    for _c in sh sed grep tar gzip sha256sum flock kill date; do
        if command -v "$_c" >/dev/null 2>&1; then printf 'ok    cmd %s\n' "$_c"; else printf 'miss  cmd %s\n' "$_c"; fi
    done
    if [ -S /tmp/dbus-artosyn ]; then printf 'ok    dbus session socket /tmp/dbus-artosyn\n'
    else printf 'info  dbus session socket /tmp/dbus-artosyn missing\n'; fi
    for _c in gdbus dbus-send dbus-monitor; do
        if command -v "$_c" >/dev/null 2>&1; then printf 'ok    cmd %s\n' "$_c"; else printf 'info  cmd %s missing\n' "$_c"; fi
    done
    if [ -e /dev/ar_lancher ]; then printf 'ok    rtos /dev/ar_lancher\n'; else printf 'info  rtos /dev/ar_lancher not ready\n'; fi
    if [ -e /dev/fb0 ]; then printf 'ok    display /dev/fb0\n'; else printf 'info  display /dev/fb0 not ready\n'; fi
    if [ -d /record ]; then printf 'ok    sd /record mounted\n'; else printf 'info  sd /record not mounted\n'; fi
    if [ -e /tmp/gui_load_ok_flag ]; then printf 'ok    gui ready\n'; else printf 'info  gui not ready\n'; fi
    df -k "$PLUGIN_ROOT" 2>/dev/null | tail -n 1
}

# Validate a plugin directory before install/pack. Prints FAIL/WARN lines and
# returns non-zero if the plugin cannot be installed.
plugin_validate() {
    _dir=${1:-}
    if [ -z "$_dir" ] || [ ! -d "$_dir" ]; then
        printf 'validate: not a directory: %s\n' "${_dir:-<none>}" >&2
        return 1
    fi
    _rc=0
    _conf=$_dir/plugin.conf
    if [ ! -f "$_conf" ]; then
        printf 'FAIL plugin.conf missing\n'
        return 1
    fi

    _id=$(manifest_get "$_conf" id)
    if [ -z "$_id" ]; then
        printf 'FAIL id missing\n'; _rc=1
    elif ! plugin_valid_id "$_id"; then
        printf 'FAIL invalid id: %s\n' "$_id"; _rc=1
    fi
    _base=$(basename "$_dir")
    if [ -n "$_id" ] && [ "$_id" != "$_base" ]; then
        printf 'WARN id %s differs from directory %s\n' "$_id" "$_base"
    fi

    for _k in name version api; do
        if [ -z "$(manifest_get "$_conf" "$_k")" ]; then
            printf 'FAIL %s missing\n' "$_k"; _rc=1
        fi
    done

    _api=$(manifest_get "$_conf" api)
    case "$_api" in
        ''|*[!0-9]*) printf 'FAIL api is not a number: %s\n' "$_api"; _rc=1 ;;
        *) if [ "$_api" -gt "$PLUGIN_API_VERSION" ]; then
               printf 'FAIL api %s newer than supported %s\n' "$_api" "$PLUGIN_API_VERSION"; _rc=1
           fi ;;
    esac

    _arch=$(manifest_get "$_conf" arch)
    case "${_arch:-any}" in
        any|arm|armhf) ;;
        *) printf 'FAIL unsupported arch: %s\n' "$_arch"; _rc=1 ;;
    esac

    if [ ! -f "$_dir/start.sh" ]; then
        printf 'FAIL start.sh missing\n'; _rc=1
    elif [ ! -x "$_dir/start.sh" ]; then
        printf 'WARN start.sh not executable (it will be run with sh)\n'
    fi
    if [ -f "$_dir/stop.sh" ] && [ ! -x "$_dir/stop.sh" ]; then
        printf 'WARN stop.sh not executable (it will be run with sh)\n'
    fi

    _dups=$(sed -n 's/^[[:space:]]*\([A-Za-z0-9_]*\)[[:space:]]*=.*/\1/p' "$_conf" \
        | sort | uniq -d)
    [ -n "$_dups" ] && printf 'WARN duplicate keys: %s\n' "$_dups"

    for _k in restart max_restarts restart_delay stop_timeout wait_timeout order; do
        _v=$(manifest_get "$_conf" "$_k")
        case "$_v" in
            ''|*[!0-9]*) [ -n "$_v" ] && { printf 'FAIL %s is not a number: %s\n' "$_k" "$_v"; _rc=1; } ;;
        esac
    done

    _wait=$(manifest_get "$_conf" wait_for)
    if [ -n "$_wait" ]; then
        _oldifs=$IFS; IFS=:
        for _p in $_wait; do
            case "$_p" in
                /?*) ;;
                *) printf 'FAIL wait_for path is not absolute: %s\n' "$_p"; _rc=1 ;;
            esac
        done
        IFS=$_oldifs
    fi

    if [ "$_rc" -eq 0 ]; then
        printf 'OK %s\n' "$_dir"
    fi
    return "$_rc"
}

# Build a sideload archive with the plugin directory at the archive root.
plugin_pack() {
    _dir=${1:-}
    _out=${2:-}
    if [ -z "$_dir" ] || [ ! -d "$_dir" ]; then
        printf 'pack: not a directory: %s\n' "${_dir:-<none>}" >&2
        return 1
    fi
    if ! plugin_validate "$_dir" >/dev/null 2>&1; then
        printf 'pack: validation failed, run: pluginctl validate %s\n' "$_dir" >&2
        return 1
    fi
    _id=$(manifest_get "$_dir/plugin.conf" id)
    _ver=$(manifest_get "$_dir/plugin.conf" version)
    if [ -z "$_out" ]; then
        _out=$(pwd)/${_id}-${_ver}.tar.gz
    fi
    _parent=$(cd "$_dir/.." && pwd) || return 1
    _base=$(basename "$_dir")
    if ( cd "$_parent" && tar cf - "$_base" | gzip -c > "$_out" ); then
        printf 'packed %s\n' "$_out"
        return 0
    fi
    printf 'pack: tar failed\n' >&2
    return 1
}

# Run a plugin in the foreground with the exact runtime environment. Intended
# for debugging; the supervisor is not involved.
plugin_run_foreground() {
    _id=$1
    plugin_valid_id "$_id" || { printf 'run: invalid id\n' >&2; return 1; }
    [ -f "$PLUGINS_DIR/$_id/plugin.conf" ] || { printf 'run: %s not installed\n' "$_id" >&2; return 1; }
    plugin_env "$_id"
    cd "$PLUGIN_DIR" || return 1
    printf 'running %s in the foreground (Ctrl-C stops it)\n' "$_id"
    if [ -x "$PLUGIN_DIR/start.sh" ]; then
        exec "$PLUGIN_DIR/start.sh"
    fi
    exec sh "$PLUGIN_DIR/start.sh"
}

# Serialize state changes with the supervisor. FD 8 is used so FD 9 can stay
# reserved for the supervisor's singleton lock.
control_lock() {
    if command -v flock >/dev/null 2>&1; then
        exec 8>"$RUN_DIR/control.lock" || return 1
        flock 8 || return 1
    fi
    return 0
}

control_unlock() {
    exec 8>&- 2>/dev/null
}
