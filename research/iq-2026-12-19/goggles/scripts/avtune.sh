#!/bin/sh
# avlive runs: "div:bin:grp:pin:tag" specs. Streams to /tmp/av_<tag>.bin, logs /tmp/av_<tag>.txt. Restores divider.
cd /tmp/wo; A=0x606320b8; o=$(./wo rd $A | cut -d" " -f2)
for s in "$@"; do
  IFS=: read d b g p t <<EOT
$s
EOT
  echo "avtune $s" >> /record/wo-hunt.log; sync
  ./wo wr $A $(printf 0x%x $d) >/dev/null; usleep 300000
  AVLIVE_STREAM=1 AVLIVE_GRP_US=$g ./$b $p -1 ${SECS:-8} > /tmp/av_$t.bin 2> /tmp/av_$t.txt
  ./wo wr $A $o >/dev/null; usleep 300000
  echo "$t: $(grep -E 'track:' /tmp/av_$t.txt | tail -3 | sed 's/.*phase err/ph/' | tr '\n' ' ')"
done
echo "final divider $(./wo rd $A)"
