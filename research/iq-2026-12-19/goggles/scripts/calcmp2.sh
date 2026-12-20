#!/bin/sh
cd /tmp/wo
for k in 1 2; do for v in 5905:0xabaa6a62:1 5906:0xefee6e62:1 5907:0x33337362:1 5927.75:0xbcbbcb62:-1 5928:0xcdcccc62:-1; do f=${v%%:*}; r=${v#*:}; w=${r%:*}; sg=${r#*:}; t=${f}_$k
  /local/usr/bin/rtcmd stop_bb; sleep 1; /local/usr/bin/rtcmd start_bb; sleep 3
  AVLIVE_STREAM=1 ./avn $w $sg 5 > /tmp/cc_$t.bin 2> /tmp/cc_$t.txt
  tftp -p -l /tmp/cc_$t.bin -r cc_$t.bin 192.168.3.1 6969; rm -f /tmp/cc_$t.bin; echo "$t done"
done; done
echo CC-END
