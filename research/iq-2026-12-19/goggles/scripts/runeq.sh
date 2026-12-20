#!/bin/sh
# runeq.sh OUT MODE WORDS... : run eqtone2; on DEAD restart the radio and resume. Stops (NO-SIGNAL) if the decoder
# is not running right after a restart, and after 15 restarts.
cd /tmp/wo; OUT=$1; MODE=$2; shift 2; SKIP=0; R=0
while :; do
  rtcmd stop_bb; sleep 1; rtcmd start_bb; sleep 4
  echo "=== start SKIP $SKIP restart $R" >> $OUT
  ./eqtone2 0xaaaa6a62 $MODE $SKIP "$@" >> $OUT 2>&1; rc=$?
  [ $rc -eq 4 ] || break
  if tail -3 $OUT | grep -q "base .* n 0"; then echo "NO-SIGNAL (decoder not running after restart)" >> $OUT; break; fi
  SKIP=$(grep "resume with SKIP" $OUT | tail -1 | awk '{print $NF}'); R=$((R+1)); [ $R -ge 15 ] && { echo "TOO-MANY-RESTARTS" >> $OUT; break; }
done
echo "RUNEQ-END rc $rc" >> $OUT
