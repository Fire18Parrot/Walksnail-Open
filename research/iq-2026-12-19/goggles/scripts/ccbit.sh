#!/bin/sh
# ccbit.sh "reg:val ..." : gain-loop change log (wo ccap) with stock value and with each reg=val.
cd /tmp/wo; mkdir -p /tmp/cb; rm -f /tmp/cb/*; rtcmd stop_bb; sleep 1; rtcmd start_bb; sleep 4
./wo ccap 0xaaaa6a62 400000 /tmp/cb/stock.bin >/dev/null 2>&1
for e in $LIST; do r=${e%%:*}; v=${e#*:}; o=$(./wo rd $r | cut -d' ' -f2); echo "ccbit $r $o -> $v" >> /record/wo-hunt.log; sync
  ./wo wr $r $v >/dev/null; sleep 1; ./wo ccap 0xaaaa6a62 400000 /tmp/cb/${r}_$v.bin >/dev/null 2>&1; ./wo wr $r $o >/dev/null; sleep 1; done
./wo ccap 0xaaaa6a62 400000 /tmp/cb/stock2.bin >/dev/null 2>&1
for f in /tmp/cb/*.bin; do tftp -p -l $f -r ${f##*/} 192.168.3.1 6969; done; echo CB-END
