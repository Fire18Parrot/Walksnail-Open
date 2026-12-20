#!/bin/sh
cd /tmp/wo
for k in 1 2 3; do for v in 5907:0x33337362:1 5929:0x1111d162:-1 5928:0xcdcccc62:-1; do f=${v%%:*}; r=${v#*:}; w=${r%:*}; sg=${r#*:}; t=p_${f}_$k
  /local/usr/bin/rtcmd stop_bb; sleep 1; /local/usr/bin/rtcmd start_bb; sleep 2
  AVLIVE_STREAM=1 ./avlive48 $w $sg 5 > /tmp/av_$t.bin 2> /tmp/av_$t.txt
  tftp -p -l /tmp/av_$t.bin -r av_$t.bin 192.168.3.1 6969; echo "$t done"
done; done
