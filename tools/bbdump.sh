#!/bin/sh
# bbdump.sh [outfile] -- dump the AR9201 baseband register space from Linux
# via /dev/mem (devmem). Confirmed readable on the V1: 0x6068xxxx is reachable
# without the RTOS.
#
#   bbdump.sh /record/bb-off.txt      # with no VTX / not receiving
#   bbdump.sh /record/bb-on.txt       # with VTX powered and linked
#   diff /record/bb-off.txt /record/bb-on.txt
#
# Dumps pages 0..5 (0x60680000-0x606805ff), the descriptor page 4, and the
# 0x60681000 block.
OUT="${1:-/record/bbdump.txt}"
: > "$OUT"

dump() {
    a=$(( $1 )); n=$(( $2 )); end=$((a + n))
    while [ "$a" -lt "$end" ]; do
        printf '%08x: ' "$a" >> "$OUT"
        devmem "$a" 32 >> "$OUT" 2>&1
        a=$((a + 4))
    done
}

echo "# baseband dump $(date 2>/dev/null)" >> "$OUT"
echo "## pages 0..5 (0x60680000..0x606805fc)" >> "$OUT"
dump 0x60680000 0x600
echo "## 0x60681000 block" >> "$OUT"
dump 0x60681000 0x100
echo "wrote $OUT ($(wc -l < "$OUT") lines)"