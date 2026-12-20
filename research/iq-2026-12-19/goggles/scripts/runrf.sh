#!/bin/sh
# runrf.sh SEL OUT : drive rfsweep over 0x00-0x7f, restarting the radio and resuming after a dead loop. Max 30 restarts.
cd /tmp/wo; SEL=$1; OUT=$2; R=0x00; B=0; n=0; echo "driver pid $$" >> $OUT
while :; do
  /local/usr/bin/rtcmd stop_bb; sleep 1; /local/usr/bin/rtcmd start_bb; sleep 5
  echo "=== start $R $B" >> $OUT; ./rfsweep $SEL 0x00 0x7f 150 $R $B >> $OUT 2>&1; rc=$?; sync
  [ $rc = 3 ] || break
  L=$(grep DEAD $OUT | tail -1); r=$(echo $L | awk '{print $3}'); b=$(echo $L | awk '{print $4}')
  b=$((b+1)); if [ $b -ge 8 ]; then b=0; r=$(printf 0x%02x $((0x$r+1))); else r=0x$r; fi
  [ "$r" = "$R" ] && [ "$b" = "$B" ] && { echo "NO-PROGRESS stop" >> $OUT; break; }
  R=$r; B=$b; n=$((n+1)); [ $n -ge 30 ] && { echo "MAX-RESTARTS stop" >> $OUT; break; }
done
echo "RUNRF-END rc $rc" >> $OUT; sync
