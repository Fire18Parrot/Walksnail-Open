#!/bin/bash
# (Re)build the QEMU user-mode guest root from repository data.
# The result is work/qemu/v1root: Sky initramfs + V1 userapp + Qt libs.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
DEST=${1:-$ROOT/work/qemu/v1root}
QEMUARM=$ROOT/work/qemu/bin/qemu-arm-static

[ -d "$ROOT/work/sky_extracted/initramfs" ] || { echo "missing Sky initramfs" >&2; exit 1; }
[ -d "$ROOT/work/fs/userapp" ] || { echo "missing V1 userapp tree" >&2; exit 1; }

rm -rf "$DEST"
cp -a "$ROOT/work/sky_extracted/initramfs" "$DEST"
cp -a "$ROOT/work/fs/userapp/." "$DEST/local/"

if [ -f "$ROOT/work/fs/uiapp/libQt4.8.7.tar.lzma" ]; then
    lzma -dc "$ROOT/work/fs/uiapp/libQt4.8.7.tar.lzma" | tar -C "$DEST" -xf -
fi

touch "$DEST/qemu-arm-static"
echo "guest root ready at $DEST"
echo "emulator: $QEMUARM"

if [ ! -x "$QEMUARM" ]; then
    cat <<'EOF'
qemu-arm-static is missing. Fetch it from Debian bookworm (the trixie package
is a symlink-only transitional package):

  mkdir -p work/qemu/bin && cd /tmp
  curl -sSLO https://ftp.debian.org/debian/pool/main/q/qemu/qemu-user-static_7.2+dfsg-7+deb12u18+b3_amd64.deb
  ar p qemu-user-static_7.2*.deb data.tar.xz | tar xJ
  cp usr/bin/qemu-arm-static "$ROOT/work/qemu/bin/"
EOF
fi
