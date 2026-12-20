#!/bin/sh
cd /tmp/wo; mkdir -p /tmp/lc; rm -f /tmp/lc/*; echo "latchcap $LIST" >> /record/wo-hunt.log; sync
for e in $LIST; do n=${e%%:*}; w=${e#*:}; ./pinlo $w 6 & P=$!; sleep 1; ./latch ${N:-300} > /tmp/lc/$n.bin; wait $P; echo "lc $n $(ls -l /tmp/lc/$n.bin | awk '{print $5}')"; done
for f in /tmp/lc/*.bin; do tftp -p -l $f -r ${f##*/} 192.168.3.1 6969; done; echo LC-END
