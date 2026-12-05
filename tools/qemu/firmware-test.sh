#!/usr/bin/env bash
# Config-driven QEMU harness for Walksnail-Open firmware testing.
#
#   tools/qemu/firmware-test.sh doctor            check config/artifacts
#   tools/qemu/firmware-test.sh setup             (re)build the user-mode root
#   tools/qemu/firmware-test.sh arm <bin> [args]  run one firmware binary
#   tools/qemu/firmware-test.sh strace <bin>      run with qemu syscall trace
#   tools/qemu/firmware-test.sh ui                run GlassesUI on a virtual fb
#   tools/qemu/firmware-test.sh smoke             run the SMOKE_BINS battery
#   tools/qemu/firmware-test.sh system [secs]     best-effort full-system boot
#
# Settings come from tools/qemu/qemu.conf (sourced, paths relative to repo root).
set -uo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
CONF="$ROOT/tools/qemu/qemu.conf"
[ -f "$CONF" ] && . "$CONF"

abspath() { case "$1" in /*) echo "$1";; "") echo "";; *) echo "$ROOT/$1";; esac; }

V1ROOT=$(abspath "$V1ROOT"); QEMUARM=$(abspath "$QEMUARM"); FAKEDEV=$(abspath "$FAKEDEV")
UIDATA=$(abspath "$UIDATA"); PRELOAD=$(abspath "$PRELOAD"); QEMUSYS=$(abspath "$QEMUSYS")
SYS_KERNEL=$(abspath "$SYS_KERNEL"); SYS_DTB=$(abspath "$SYS_DTB"); SYS_LOG=$(abspath "$SYS_LOG")

cmd=${1:-help}; shift || true

run_user() {  # $1 = "strace" or "" ; rest = command
    local st=$1; shift
    [ -x "$QEMUARM" ] || { echo "missing QEMUARM=$QEMUARM (run: firmware-test.sh setup)"; exit 1; }
    [ -d "$V1ROOT" ] || { echo "missing V1ROOT=$V1ROOT (run: firmware-test.sh setup)"; exit 1; }
    touch "$V1ROOT/qemu-arm-static"
    local devargs=(--dev /dev)
    [ -d "$FAKEDEV" ] && devargs=(--bind "$FAKEDEV" /dev)
    local preargs=() envs=()
    if [ -n "$PRELOAD" ] && [ -f "$PRELOAD" ]; then
        touch "$V1ROOT/$(basename "$PRELOAD")"
        preargs+=(--ro-bind "$PRELOAD" "/$(basename "$PRELOAD")")
        envs+=(--setenv LD_PRELOAD "/$(basename "$PRELOAD")")
    fi
    local qargs=()
    [ "$st" = strace ] && qargs+=(-strace)
    exec bwrap --unshare-all --die-with-parent \
        --ro-bind "$V1ROOT" / "${devargs[@]}" --proc /proc --tmpfs /tmp \
        "${preargs[@]}" \
        --ro-bind "$QEMUARM" /qemu-arm-static \
        --setenv LD_LIBRARY_PATH /lib:/usr/lib:/local/usr/lib \
        "${envs[@]}" \
        --chdir / /qemu-arm-static "${qargs[@]}" "$@"
}

case "$cmd" in
setup)
    exec bash "$ROOT/tools/qemu/setup-root.sh"
    ;;
doctor)
    echo "root        : $ROOT"
    echo "config      : $CONF"
    for v in V1ROOT QEMUARM FAKEDEV UIDATA PRELOAD QEMUSYS SYS_KERNEL SYS_DTB; do
        eval "p=\$$v"
        if [ -z "$p" ]; then printf '%-12s: (unset)\n' "$v"
        elif [ -e "$p" ]; then printf '%-12s: OK   %s\n' "$v" "$p"
        else printf '%-12s: MISS %s\n' "$v" "$p"; fi
    done
    [ -x "$V1ROOT/bin/busybox" ] && echo "guest busybox: OK" || echo "guest root not built (run setup)"
    ;;
arm)     run_user ""       "$@" ;;
strace)  run_user strace   "$@" ;;
ui)
    exec bash "$ROOT/tools/qemu/run-ui.sh" "$@"
    ;;
smoke)
    fail=0
    for b in $SMOKE_BINS; do
        echo "===== $b ====="
        timeout 8 bash "$0" arm "$b" 2>&1 | head -4
        [ "${PIPESTATUS[0]}" = 124 ] && echo "[timeout]"
    done
    ;;
bringup)
    # Boot the stock AR9201 kernel on the locally built minimal "artosyn" machine.
    exec bash "$ROOT/tools/qemu/run-artosyn.sh" "$@"
    ;;
system)
    secs=${1:-$SYS_TIMEOUT}
    [ -x "$QEMUSYS" ] || { echo "missing QEMUSYS=$QEMUSYS"; exit 1; }
    [ -f "$SYS_KERNEL" ] || { echo "missing SYS_KERNEL=$SYS_KERNEL"; exit 1; }
    mkdir -p "$(dirname "$SYS_LOG")"
    rc_args=()
    [ -n "${SYS_READCONFIG:-}" ] && rc_args=(-readconfig "$(abspath "$SYS_READCONFIG")")
    echo "NOTE: full-system boot of the AR9201 is not supported by QEMU; this will"
    echo "      most likely hang with no output. See analysis/qemu.md."
    echo "cmd: qemu-system-arm -M $SYS_MACHINE -cpu $SYS_CPU -smp $SYS_SMP -m $SYS_MEM"
    echo "     -kernel $SYS_KERNEL -dtb $SYS_DTB -append '$SYS_APPEND'"
    dbg_args=()
    if [ "${SYS_DEBUG:-0}" = 1 ]; then
        mkdir -p "$(dirname "$SYS_DEBUG_LOG")"
        dbg_args=(-d in_asm,unimp,guest_errors -D "$SYS_DEBUG_LOG")
        echo "debug log: $SYS_DEBUG_LOG"
    fi
    LD_LIBRARY_PATH="$ROOT/work/qemu/sysroot/usr/lib" \
    timeout "$secs" "$QEMUSYS" \
        -M "$SYS_MACHINE" -cpu "$SYS_CPU" -smp "$SYS_SMP" -m "$SYS_MEM" \
        "${rc_args[@]}" "${dbg_args[@]}" \
        -kernel "$SYS_KERNEL" -dtb "$SYS_DTB" -append "$SYS_APPEND" \
        -display none -monitor none -no-reboot \
        -serial file:"$SYS_LOG" ; rc=$?
    echo "exit=$rc (124 = timed out/hung)  serial log: $SYS_LOG"
    [ -s "$SYS_LOG" ] && { echo '--- serial (head) ---'; head -c 800 "$SYS_LOG"; echo; }
    ;;
help|*)
    sed -n '2,20p' "$0" | sed 's/^# \{0,1\}//'
    ;;
esac
