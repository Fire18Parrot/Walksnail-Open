#!/bin/sh
# 20 MHz vs 40 MHz receive mode: line-tone vs LO offset around a 5917 MHz VTX. MODE=20 or 40.
# 40 needs a power-cycle afterwards to leave 40 MHz mode.
cd /tmp/wo; wget -q -O /tmp/bw40sweep.list http://192.168.3.1:8000/bw40sweep.list
echo "bw40sweep MODE=$MODE start" >> /record/wo-hunt.log; sync
/local/usr/bin/rtcmd stop_bb; sleep 1; /local/usr/bin/rtcmd start_bb; sleep 3
[ "$MODE" = 40 ] && { /local/usr/bin/rtcmd slave capture 1 5927 5 6 4 5 0 0 0 0; sleep 2; }
echo "mode $MODE: 150=$(./wo rd 0x60680150) a4=$(./wo rd 0x606800a4)"
for e in $(cat /tmp/bw40sweep.list); do o=${e%%:*}; w=${e#*:}
  ./wo gcap $w 60000 /tmp/s.bin > /tmp/s.txt; echo "off $o $(cat /tmp/s.txt)"
  tftp -p -l /tmp/s.bin -r m${MODE}_o$o.bin 192.168.3.1 6969
done
echo SW-END
