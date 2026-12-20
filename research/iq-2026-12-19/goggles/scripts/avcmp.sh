#!/bin/sh
# avlive at several baseband clock dividers; streams to /tmp/av_<div>.bin, log to /tmp/av_<div>.txt. Restores divider.
cd /tmp/wo; A=0x606320b8; o=$(./wo rd $A | cut -d" " -f2)
for b in avlive48 avlive96; do [ -x $b ] || { wget -q -O $b http://192.168.3.1:8000/bin/$b; chmod +x $b; }; done
run() { # div bin grp
  echo "avlive div $1" >> /record/wo-hunt.log; sync
  ./wo wr $A $(printf 0x%x $1) >/dev/null; usleep 300000
  AVLIVE_STREAM=1 AVLIVE_GRP_US=$3 ./$2 0x8888c862 -1 ${SECS:-8} > /tmp/av_$1.bin 2> /tmp/av_$1.txt
  ./wo wr $A $o >/dev/null; usleep 300000
  echo "div $1 ($2, grp $3): $(wc -c < /tmp/av_$1.bin) bytes; $(grep -E 'acquired|screen' /tmp/av_$1.txt | tail -2 | tr '\n' ' ')"
}
run 200 avlive48 1.5
run 100 avlive48 1.0
run 70 avlive96 0.6
run 50 avlive96 0.45
echo "final divider $(./wo rd $A)"
