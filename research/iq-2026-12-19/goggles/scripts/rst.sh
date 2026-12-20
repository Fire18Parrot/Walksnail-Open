#!/bin/sh
cd /tmp/wo; mkdir -p /tmp/rs; rm -f /tmp/rs/*
/local/usr/bin/rtcmd stop_bb; sleep 1; /local/usr/bin/rtcmd start_bb; sleep 2
for t in 1 2 3; do for fw in in:0xcdcc8c62 far:0xabaaaa5b; do f=${fw%:*}; w=${fw#*:}
  echo "t$t $f $(./wo msnap $w 300 /tmp/rs/rs_${t}_$f.bin 0x408 0x414)"; done; sleep 5; done
for x in /tmp/rs/*.bin; do tftp -p -l $x -r ${x##*/} 192.168.3.1 6969; done
