#!/bin/bash
# Boot the VTX's own U-Boot and/or kernel under the local -M artosyn QEMU
# machine. Companion to run-artosyn.sh, which boots the Gnd/V1 kernel instead.
#
# Usage:
#   run-vtx.sh uboot <path/to/sky uboot0.img>
#   run-vtx.sh kernel <path/to/sky kernel0.img>
#
# "uboot" strips the 64-byte OTRA header and injects the raw image at its
# link address (0x81c00000, read from the header) via the generic loader,
# with the CPU's reset PC pointed straight at it -- SPL/miniloader are not
# emulated, so this only works because uboot0.img is itself fully
# position-dependent code that doesn't expect prior hardware init beyond
# what reaches an early console.
#
# "kernel" boots kernel0.img (a self-extracting zImage, uImage-wrapped,
# load/entry 0x83000000) the normal QEMU way via -kernel/-dtb, using
# sky-vtx.dts (the VTX's own recovered DTS, compiled on the fly).
set -eu
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
QEMU="${QEMU:-$HERE/../../work/qemu/src/build/qemu-system-arm}"
MODE="${1:?usage: run-vtx.sh uboot|kernel <image>}"
IMG="${2:?usage: run-vtx.sh uboot|kernel <image>}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

case "$MODE" in
  uboot)
    # 64-byte OTRA header: bytes 0x0c-0x0f = load address (LE u32).
    LOAD_ADDR=$(python3 -c "
import struct
d = open('$IMG','rb').read(16)
print('0x%08x' % struct.unpack('<I', d[0x0c:0x10])[0])
")
    tail -c +65 "$IMG" > "$WORK/payload.bin"
    exec "$QEMU" -M artosyn -cpu cortex-a7 -m 2G -nographic \
      -device "loader,file=$WORK/payload.bin,addr=$LOAD_ADDR" \
      -device "loader,addr=$LOAD_ADDR,cpu-num=0"
    ;;
  kernel)
    tail -c +65 "$IMG" > "$WORK/kernel_payload.bin"   # strip the uImage header
    dtc -I dts -O dtb -o "$WORK/sky-vtx.dtb" "$HERE/sky-vtx.dts"
    exec "$QEMU" -M artosyn -cpu cortex-a7 -m 1G -nographic \
      -kernel "$WORK/kernel_payload.bin" \
      -dtb "$WORK/sky-vtx.dtb" \
      -append "console=ttyS0,115200 earlycon=uart,mmio32,0x40500000"
    ;;
  *)
    echo "unknown mode: $MODE (expected uboot|kernel)" >&2
    exit 1
    ;;
esac
