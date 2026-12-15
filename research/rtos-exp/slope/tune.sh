#!/bin/sh
PATH=$PATH:/local/usr/bin:/tmp/wo; cd /tmp/wo; : > tune.bin; : > tune.idx
seqw() { memtool dump 0x8e800004 4 | od -An -tu4 | tr -d ' '; }
one() { s0=$(seqw); rtcmd sdk_obs $1 >/dev/null; i=0
  while [ "$(seqw)" = "$s0" ]; do i=$((i+1)); [ $i -gt 60 ] && { echo "TIMEOUT $1"; exit 1; }; sleep 0.05; done
  memtool dump 0x8e800000 0x6100 >> tune.bin; echo "$1" >> tune.idx; }
L="0xd0 0xd4 0xd8 0xe8 0xf8"
w() { for o in $L; do printf "%s=%s " $o $1; done; }
for r in 1 2 3; do
  one "50"
  one "50 $(w 0xdddd9d62)"
  one "50 $(w 0xaaaaaa5b)"
  one "50 restart $(w 0xdddd9d62)"
  one "50 restart $(w 0xaaaaaa5b)"
done
echo done
