#!/bin/sh
# pin3.sh: compare LO pin conditions. For each: LO-state samples, chain activity, gain change log.
cd /tmp/wo; mkdir -p /tmp/p3; rm -f /tmp/p3/*
for cond in "d8:0x0d8" "d8d0:0x0d8 0x0d0" "d8d0d4:0x0d8 0x0d0 0x0d4"; do n=${cond%%:*}; slots=${cond#*:}
  rtcmd stop_bb; sleep 1; rtcmd start_bb; sleep 5
  echo "pin3 $n slots $slots" >> /record/wo-hunt.log; sync
  ./pinlo2 0xaaaa6a62 14 $slots & P=$!; sleep 2; echo "== $n"
  on=0; for i in $(seq 1 30); do ./rfspi 0 1 lo 2>/dev/null | grep -q "c5 62 6a aa aa  c7 62 6a aa aa" && on=$((on+1)); usleep 100000; done; echo "$n on-pin $on/30"
  ./chact 100 3; ./wo ccap 0xaaaa6a62 300000 /tmp/p3/$n.bin >/dev/null 2>&1; wait $P
done
for f in /tmp/p3/*.bin; do tftp -p -l $f -r ${f##*/} 192.168.3.1 6969; done; echo P3-END
