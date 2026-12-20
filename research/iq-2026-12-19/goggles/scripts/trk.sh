#!/bin/sh
# trk.sh : fresh radio, snapshot, then duty capture every 60 s for 15 min, final snapshot.
cd /tmp/wo; D=/record/snap; rm -rf $D; mkdir -p $D
/local/usr/bin/rtcmd stop_bb; sleep 1; /local/usr/bin/rtcmd start_bb; sleep 5
sh /tmp/snap.sh fresh
i=1; while [ $i -le 15 ]; do sleep 55; ./wo ccap 0xaaaa6a62 400000 $D/t$(printf %02d $i)_cc.bin >/dev/null; echo "t$i $(cut -d' ' -f1 /proc/uptime)" >> $D/index.txt; sync; i=$((i+1)); done
sh /tmp/snap.sh late; echo TRK-END >> $D/index.txt; sync
