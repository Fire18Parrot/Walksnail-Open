#!/bin/sh
# rfcand.sh: hold each RF candidate on chip 5 while taking a ccap; baseline before and after.
cd /tmp/wo; wget -q -O rfhold http://192.168.3.1:8000/bin/rfhold; chmod +x rfhold; mkdir -p /tmp/rfc7; rm -f /tmp/rfc7/*
/local/usr/bin/rtcmd stop_bb; sleep 1; /local/usr/bin/rtcmd start_bb; sleep 5
./wo ccap 0xaaaa6a62 400000 /tmp/rfc7/base1.bin >/dev/null
for t in 61:06 61:12 34:80 36:e2 70:01 1b:c0 56:11 6b:0c; do r=0x${t%:*}; val=0x${t#*:}
  ./rfhold 7 $r $val 3500 & H=$!; usleep 400000
  ./wo ccap 0xaaaa6a62 400000 /tmp/rfc7/r${t%:*}_${t#*:}.bin >/dev/null; wait $H; sleep 0.5
done
./wo ccap 0xaaaa6a62 400000 /tmp/rfc7/base2.bin >/dev/null
for f in /tmp/rfc7/*.bin; do tftp -p -l $f -r ${f##*/} 192.168.3.1 6969; done; echo RFC7-END
