#!/bin/sh
# snap.sh NAME : read-only state snapshot: BB 0x000-0x7fc x10 rounds (LO pinned), RF 0x00-0x7f both chips, ccap duty capture.
cd /tmp/wo; D=/record/snap; mkdir -p $D; N=$1
./wo msnap 0xaaaa6a62 10 $D/${N}_bb.bin >/dev/null
R=""; i=0; while [ $i -lt 128 ]; do R="$R $(printf 0x%02x $i)"; i=$((i+1)); done
./pinlo 0xaaaa6a62 30 & P=$!; usleep 300000
./rfspi 5 10 $R > $D/${N}_rf5.txt; ./rfspi 7 10 $R > $D/${N}_rf7.txt
kill $P 2>/dev/null; wait $P 2>/dev/null
./wo ccap 0xaaaa6a62 400000 $D/${N}_cc.bin >/dev/null
echo "$N $(cut -d' ' -f1 /proc/uptime)" >> $D/index.txt; sync
