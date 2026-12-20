#!/bin/sh
# lane.sh: BB 0x1fc lane-remap test. Restores 0x1fc after each step.
cd /tmp/wo
rtcmd stop_bb; sleep 1; rtcmd start_bb; sleep 5
B=$(./wo rd 0x606801fc | cut -d' ' -f2); echo "L0 0x1fc $B"
case $B in 0x43300000) ;; *) echo "UNEXPECTED, stop"; exit 1;; esac
./pinlo 0xaaaa6a62 50 & P=$!; sleep 2
echo "== base"; ./chact 100 4
for pair in "v1:0x40300000" "v2:0x43000000" "v3:0x43100000" "v4:0x43200000"; do
  n=${pair%%:*}; v=${pair#*:}
  echo "lane test $n 0x1fc -> $v" >> /record/wo-hunt.log; sync
  ./wo wr 0x606801fc $v >/dev/null; sleep 0.3; echo "== $n $v"; ./chact 100 4
  echo "lane restore $B" >> /record/wo-hunt.log; sync
  ./wo wr 0x606801fc $B >/dev/null; sleep 0.5; echo "== restored $(./wo rd 0x606801fc)"; ./chact 100 2
done
wait $P; ./wo rd 0x606801fc; echo LANE-END
