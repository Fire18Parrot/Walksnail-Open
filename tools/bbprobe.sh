#!/bin/sh
# bbprobe.sh -- probe the AR9201 baseband register space from Linux.
#
# Uses the RTOS CLI via `rtcmd` (writes to /dev/remote_cmd). The reply of
# read_bb_reg is printed by the RTOS to its log, which appears on the serial
# console (it is NOT on this script's stdout). Capture the serial console to
# see the values.
#
# Address model: addr = 0x60680000 + page*0x100 + reg  (reg 0..0xff)
#
#   bbprobe.sh read  <page> <reg>
#   bbprobe.sh write <page> <reg> <value>
#   bbprobe.sh dump  <page>            read reg 0..0xfc step 4
#   bbprobe.sh watch <page> <reg> [n]  read n times (spot a live counter)
#
# Sensible first probes (read-only):
#   bbprobe.sh read 0 0x1c      # 0x6068001c  tx interleave DMA
#   bbprobe.sh read 0 0xe4      # 0x606800e4  rx slot descriptor ptr
#   bbprobe.sh read 3 0x08      # 0x60680308  rx de-interleave DMA
#   bbprobe.sh read 3 0x40      # 0x60680340  ldpc/harq DMA
#   bbprobe.sh dump 0
#   bbprobe.sh dump 0x10        # 0x60681000 block
R="${RTCMD:-rtcmd}"
DELAY="${DELAY:-30000}"   # us between commands

case "$1" in
  read)  shift; exec "$R" read_bb_reg "$@" ;;
  write) shift; exec "$R" write_bb_reg "$@" ;;
  dump)
    p="${2:-0}"; r=0
    while [ "$r" -le 252 ]; do
      "$R" read_bb_reg "$p" "$r"
      usleep "$DELAY" 2>/dev/null || sleep 0.05
      r=$((r + 4))
    done
    ;;
  watch)
    p="$2"; r="$3"; n="${4:-50}"; i=0
    while [ "$i" -lt "$n" ]; do
      "$R" read_bb_reg "$p" "$r"
      usleep "$DELAY" 2>/dev/null || sleep 0.05
      i=$((i + 1))
    done
    ;;
  *)
    echo "usage: $0 read <page> <reg> | write <page> <reg> <val> | dump <page> | watch <page> <reg> [n]"
    exit 2
    ;;
esac