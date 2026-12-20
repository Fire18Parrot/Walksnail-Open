#!/bin/sh
cd /tmp/wo
for fw in $(wget -q -O - http://192.168.3.1:8000/tsweep.list); do t=t_${fw%:*}; w=${fw#*:}
  /local/usr/bin/rtcmd stop_bb; sleep 1; /local/usr/bin/rtcmd start_bb; sleep 2
  AVLIVE_STREAM=1 ./avlive48 $w -1 6 > /tmp/av_$t.bin 2> /tmp/av_$t.txt
  echo "$t: $(grep track: /tmp/av_$t.txt | tail -1 | sed 's/.*phase err/ph/')"
  tftp -p -l /tmp/av_$t.bin -r av_$t.bin 192.168.3.1 6969
done
