#!/bin/sh
# rfcand.sh: hold each RF candidate on chip 5 while taking a ccap; baseline before and after.
cd /tmp/wo; wget -q -O rfhold http://192.168.3.1:8000/bin/rfhold; chmod +x rfhold; mkdir -p /tmp/rfc; rm -f /tmp/rfc/*
/local/usr/bin/rtcmd stop_bb; sleep 1; /local/usr/bin/rtcmd start_bb; sleep 5
./wo ccap 0xaaaa6a62 400000 /tmp/rfc/base1.bin >/dev/null
for t in 03:82 12:c2 64:08 78:80 4a:80 4d:50 46:84 61:40; do r=0x${t%:*}; val=0x${t#*:}
  ./rfhold 5 $r $val 3500 & H=$!; usleep 400000
  ./wo ccap 0xaaaa6a62 400000 /tmp/rfc/r${t%:*}_${t#*:}.bin >/dev/null; wait $H; sleep 0.5
done
./wo ccap 0xaaaa6a62 400000 /tmp/rfc/base2.bin >/dev/null
for f in /tmp/rfc/*.bin; do tftp -p -l $f -r ${f##*/} 192.168.3.1 6969; done; echo RFC-END
