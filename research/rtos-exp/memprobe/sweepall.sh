#!/bin/sh
# sweepall.sh: run sweep.sh to the end; after each hang wait for the goggles to come back (gwatch.sh up),
# give them time to boot SSH, and resume. Prints one line per event.
D=$(dirname "$0"); S=.
while :; do
  "$D/sweep.sh"; rc=$?
  [ $rc -eq 0 ] && { echo "$(date +%T) sweep complete"; exit 0; }
  echo "$(date +%T) sweep stopped (rc $rc), next $(cat $D/sweep.state); waiting for goggles"
  "$D/gwatch.sh" up >/dev/null
  i=0; until timeout 8 $S/gssh.sh true 2>/dev/null; do i=$((i + 1)); [ $i -gt 30 ] && { echo "ssh never came back"; exit 3; }; sleep 5; done
  sleep 15; echo "$(date +%T) goggles back, resuming"
done
