#!/bin/bash
# Run the stock GlassesUI Qt app under QEMU user-mode against the fbfake
# framebuffer shim. The UI depends on live /dev/baseband replies and input, so
# it initialises its Qt linuxfb screen but does not render a usable frame yet.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
V1ROOT=${V1ROOT:-$ROOT/work/qemu/v1root}
QEMUARM=${QEMUARM:-$ROOT/work/qemu/bin/qemu-arm-static}
FAKEDEV=${FAKEDEV:-$ROOT/work/qemu/fakedev}
UIDATA=${UIDATA:-$ROOT/work/qemu/uidata}
SHIM=$ROOT/tools/qemu/fbfake-arm.so

# Build the shim on demand.
if [ ! -f "$SHIM" ] || [ "$ROOT/tools/qemu/fbfake.c" -nt "$SHIM" ]; then
    clang -target armv7a-linux-gnueabihf -mfloat-abi=hard -mfpu=neon-vfpv4 \
        -O2 -fPIC -shared -nostdlib -fuse-ld=lld -o "$SHIM" "$ROOT/tools/qemu/fbfake.c"
fi

# Keep a full-size backing file for the virtual framebuffer.
truncate -s 16M "$FAKEDEV/fb0"
[ -f "$UIDATA/GlassesUI" ] || cp "$ROOT/work/fs/ui/GlassesUI" "$UIDATA/GlassesUI"
touch "$V1ROOT/fbfake-arm.so" "$V1ROOT/qemu-arm-static"

# Default to the stock Qt invocation when the caller passes nothing.
if [ "$#" -eq 0 ]; then
    set -- /tmp/GlassesUI -qws -nomouse -t 0 -v 1
fi

exec bwrap --unshare-all --die-with-parent \
    --ro-bind "$V1ROOT" / \
    --bind "$FAKEDEV" /dev --proc /proc \
    --bind "$UIDATA" /tmp \
    --ro-bind "$SHIM" /fbfake-arm.so \
    --ro-bind "$QEMUARM" /qemu-arm-static \
    --setenv LD_LIBRARY_PATH /lib:/usr/lib:/local/usr/lib \
    --setenv LD_PRELOAD /fbfake-arm.so \
    --setenv QT_QWS_FONTDIR /tmp/font \
    --chdir /tmp /qemu-arm-static "$@"
