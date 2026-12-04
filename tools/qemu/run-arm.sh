#!/bin/bash
# Run an ARM (armhf) binary from the recovered V1/Sky root filesystem in user-mode
# QEMU, inside a bubblewrap sandbox.
#
#   tools/qemu/run-arm.sh /local/usr/bin/boot_assist [args...]
#   ST=1 tools/qemu/run-arm.sh /local/usr/bin/fpv_grd_service   # syscall trace
#
# Env overrides: V1ROOT, QEMUARM, FAKEDEV, PRELOAD.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
V1ROOT=${V1ROOT:-$ROOT/work/qemu/v1root}
QEMUARM=${QEMUARM:-$ROOT/work/qemu/bin/qemu-arm-static}
FAKEDEV=${FAKEDEV:-$ROOT/work/qemu/fakedev}
PRELOAD=${PRELOAD:-}
ST=${ST:-0}

[ -x "$QEMUARM" ] || { echo "missing $QEMUARM (see tools/qemu/README.md)" >&2; exit 1; }
[ -d "$V1ROOT" ] || { echo "missing $V1ROOT (run tools/qemu/setup-root.sh)" >&2; exit 1; }
touch "$V1ROOT/qemu-arm-static"

qargs=()
[ "$ST" = 1 ] && qargs+=(-strace)

devargs=(--dev /dev)
[ -d "$FAKEDEV" ] && devargs=(--bind "$FAKEDEV" /dev)

# Optional virtual devices. RECORD=dir binds a fake SD card at /record;
# FACTORY=dir and LOCAL=dir expose writable /factory and /local so tools that
# merge config can run end to end without touching real media.
extra=()
[ -n "${RECORD:-}" ] && extra+=(--bind "$RECORD" /record)
[ -n "${FACTORY:-}" ] && extra+=(--bind "$FACTORY" /factory)
[ -n "${LOCAL:-}" ] && extra+=(--bind "$LOCAL" /local)

preargs=()
if [ -n "$PRELOAD" ]; then
    [ -f "$PRELOAD" ] || { echo "missing preload $PRELOAD" >&2; exit 1; }
    touch "$V1ROOT/$(basename "$PRELOAD")"
    preargs+=(--ro-bind "$PRELOAD" "/$(basename "$PRELOAD")")
    export PRELOAD_NAME="/$(basename "$PRELOAD")"
fi

exec bwrap --unshare-all --die-with-parent \
    --ro-bind "$V1ROOT" / \
    "${devargs[@]}" --proc /proc --tmpfs /tmp \
    "${extra[@]}" \
    "${preargs[@]}" \
    --ro-bind "$QEMUARM" /qemu-arm-static \
    --setenv LD_LIBRARY_PATH /lib:/usr/lib:/local/usr/lib \
    ${PRELOAD_NAME:+--setenv LD_PRELOAD "$PRELOAD_NAME"} \
    --chdir / /qemu-arm-static "${qargs[@]}" "$@"
