#!/bin/sh
# Decoder de-interleave buffer captures (0x30170000, 144 KiB) with the RX LO pinned. LIST="name:pinword ...".
cd /tmp/wo; L=/record/wo-hunt.log; mkdir -p /tmp/dc; rm -f /tmp/dc/*
echo "deccap start $LIST" >> $L; sync
rtcmd stop_bb; sleep 1; rtcmd start_bb; sleep 4
for e in $LIST; do n=${e%%:*}; w=${e#*:}
  ./pinlo $w 8 & P=$!; sleep 2
  ./memsnap 0x30170000 147456 ${N:-24} 120 > /tmp/dc/$n.bin
  wait $P; echo "deccap $n done" >> $L; sync; echo "cap $n $(ls -l /tmp/dc/$n.bin | awk '{print $5}')"
done
for f in /tmp/dc/*.bin; do tftp -p -l $f -r ${f##*/} 192.168.3.1 6969; done
echo DC-END
