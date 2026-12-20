#!/bin/sh
# lp3.sh: value steps of gain-loop setup words, one at a time; restore + verify + alive check after each.
cd /tmp/wo
/local/usr/bin/rtcmd stop_bb; sleep 1; /local/usr/bin/rtcmd start_bb; sleep 5
./pinlo 0xaaaa6a62 200 & P=$!; sleep 1
echo "== base"; ./chact 100 3
for t in 0x124:0x250a2324 0x124:0x250a2390 0x124:0x250a1248 0x124:0x250a4648 \
         0x120:0x58708098 0x120:0x48546066 0x120:0x606c7884 \
         0x1ac:0x051eb852 0x1ac:0x0147ae14 0x1a8:0x051eb852 0x1a8:0x0147ae14; do
  o=${t%%:*}; v=${t#*:}; A=$(printf 0x%x $((0x60680000+o))); S=$(./wo rd $A | cut -d' ' -f2)
  echo "lp3 $o $S -> $v" >> /record/wo-hunt.log; sync; usleep 20000
  ./wo wr $A $v >/dev/null; sleep 0.3; echo "== $o $S -> $v rb $(./wo rd $A | cut -d' ' -f2)"; ./chact 100 4
  ./wo wr $A $S >/dev/null; echo "lp3 restore $o $S" >> /record/wo-hunt.log; sync; sleep 0.4
  r=$(./wo rd $A | cut -d' ' -f2); a=$(./chact 100 1 | awk '{print $3}'); echo "   restored $r alive c0=$a"
  [ "$r" = "$S" ] && [ "${a:-0}" -gt 300 ] || { echo "STOP: not restored or loop dead"; break; }
done
kill $P 2>/dev/null; wait; echo LP3-END
