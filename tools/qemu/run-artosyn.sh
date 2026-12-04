#!/bin/bash
# Boot a stock AR9201 kernel on the locally built minimal "artosyn" QEMU machine.
# This is a bring-up stub (RAM + GIC + UART); expect partial boot and study output.
#
#   tools/qemu/run-artosyn.sh [kernel-image] [dtb]
# Env: APPEND, QEMUSYS, MEM
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
QEMU=${QEMUSYS:-$ROOT/work/qemu/src/build/qemu-system-arm}
KERNEL=${1:-$ROOT/work/gnd2426_extracted/kernel.img}
DTB=${2:-$ROOT/work/qemu/artosyn-bringup.dtb}
MEM=${MEM:-1024M}
APPEND=${APPEND:-"console=ttyS0,115200 earlycon=uart,mmio32,0x40500000 keep_bootcon ignore_loglevel"}

[ -x "$QEMU" ] || { echo "missing $QEMU (build it: ninja -C work/qemu/src/build qemu-system-arm)"; exit 1; }
[ -f "$DTB" ] || bash "$ROOT/tools/qemu/patch-dtb.sh" "$ROOT/work/gnd_extracted/dtb0.img" "$DTB"

echo "machine : artosyn (stub)"
echo "kernel  : $KERNEL"
echo "dtb     : $DTB"
echo "append  : $APPEND"
exec "$QEMU" -M artosyn -cpu cortex-a7 -m "$MEM" \
    -kernel "$KERNEL" -dtb "$DTB" -append "$APPEND" \
    -nographic -monitor none -no-reboot
