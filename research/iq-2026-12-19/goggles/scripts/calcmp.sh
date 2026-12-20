#!/bin/sh
# Picture quality: fixed LOs vs the auto-calibrated channel tune. Restart before each run.
cd /tmp/wo; wget -q -O avn http://192.168.3.1:8000/bin/avlive48n; chmod +x avn
for k in 1 2; do for v in 5926:0x4444c462 5927:0x8888c862 5928:0xcdcccc62 5929:0x1111d162 cal:R8; do t=${v%%:*}_$k; w=${v#*:}
  /local/usr/bin/rtcmd stop_bb; sleep 1; /local/usr/bin/rtcmd start_bb; sleep 3
  AVLIVE_STREAM=1 ./avn $w -1 5 > /tmp/cc_$t.bin 2> /tmp/cc_$t.txt
  grep -E "strongest|tuned" /tmp/cc_$t.txt | sed "s/^/$t: /"
  tftp -p -l /tmp/cc_$t.bin -r cc_$t.bin 192.168.3.1 6969; rm -f /tmp/cc_$t.bin
done; done
echo CC-END
