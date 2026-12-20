#!/bin/sh
# r1a4.sh: change one byte of BB 0x1a4 at a time, read RF reg 0 on both chips. Restores 0x1a4.
cd /tmp/wo; R=0x606801a4; B=$(./wo rd $R | cut -d' ' -f2); echo "B $B"; [ "$B" = 0x74743434 ] || { echo UNEXPECTED; exit 1; }
./pinlo 0xaaaa6a62 60 & P=$!; sleep 1
echo "== base"; ./chact 100 2; ./rfspi 5 300 0x00; ./rfspi 7 300 0x00
for v in 0x7c743434 0x747c3434 0x74747434 0x74743474; do
  echo "r1a4 0x1a4 -> $v" >> /record/wo-hunt.log; sync
  ./wo wr $R $v >/dev/null; sleep 0.5; echo "== $v rb $(./wo rd $R | cut -d' ' -f2)"
  ./chact 100 2; ./rfspi 5 300 0x00; ./rfspi 7 300 0x00
  ./wo wr $R $B >/dev/null; echo "r1a4 restore $B" >> /record/wo-hunt.log; sync; sleep 0.5
  echo "== restored $(./wo rd $R | cut -d' ' -f2)"; ./rfspi 5 200 0x00; ./rfspi 7 200 0x00
done
kill $P 2>/dev/null; wait; ./wo rd $R; echo R1A4-END
