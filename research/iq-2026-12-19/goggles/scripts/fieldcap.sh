#!/bin/sh
# FIELD captures: LIST="name:reg:val:lopin ..." ; set reg=val, pin LO, 8 decoder snapshots, restore.
cd /tmp/wo; mkdir -p /tmp/fc; rm -f /tmp/fc/*; echo "fieldcap $LIST" >> /record/wo-hunt.log; sync
rtcmd stop_bb; sleep 1; rtcmd start_bb; sleep 4
for e in $LIST; do n=$(echo $e | cut -d: -f1); r=$(echo $e | cut -d: -f2); v=$(echo $e | cut -d: -f3); w=$(echo $e | cut -d: -f4)
  o=$(./wo rd $r | cut -d' ' -f2); echo "fieldcap $n $r $o -> $v" >> /record/wo-hunt.log; sync
  ./pinlo $w 6 & P=$!; sleep 1; [ "$v" != "-" ] && ./wo wr $r $v >/dev/null; sleep 1
  ./memsnap 0x30170000 147456 8 150 > /tmp/fc/$n.bin; ./wo wr $r $o >/dev/null; wait $P; echo "fc $n $o"; sleep 1
done
for f in /tmp/fc/*.bin; do tftp -p -l $f -r ${f##*/} 192.168.3.1 6969; done; echo FC-END
