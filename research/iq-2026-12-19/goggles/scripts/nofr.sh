#!/bin/sh
cd /tmp/wo; /local/usr/bin/rtcmd stop_bb; sleep 1; /local/usr/bin/rtcmd start_bb; sleep 2
for fw in 5927p8:0x58f2cb62 5928:0xcdcccc62 5500:0xabaaaa5b 5929:0x1111d162; do t=n_${fw%:*}; w=${fw#*:}
  AVLIVE_STREAM=1 ./avlive48 $w -1 8 1 0.55 0.375 0 > /tmp/av_$t.bin 2> /tmp/av_$t.txt
  echo "$t: $(grep -E 'track:' /tmp/av_$t.txt | tail -2 | sed 's/.*phase err/ph/' | tr '\n' ' ')"
  tftp -p -l /tmp/av_$t.bin -r av_$t.bin 192.168.3.1 6969; tftp -p -l /tmp/av_$t.txt -r av_$t.txt 192.168.3.1 6969
done
