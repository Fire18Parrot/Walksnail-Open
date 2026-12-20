#!/bin/sh
# postav.sh : no restart; avlive 8 s, then snapshot + duty captures at +0, +30, +60, +120 s.
cd /tmp/wo; D=/record/snap
AVLIVE_STREAM=1 ./avlive48 0x8888c862 -1 8 > /dev/null 2> /tmp/pav.txt; grep -E "acquired|track:" /tmp/pav.txt | tail -1
sh /tmp/snap.sh postav
for s in 30 60 120; do sleep 30; [ $s = 120 ] && sleep 30; ./wo ccap 0xaaaa6a62 400000 $D/pav$s.bin >/dev/null; done
sync; echo PAV-END
