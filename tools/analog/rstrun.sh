#!/bin/sh
# rstrun.sh PIN MS OFF...: reset-latched sweep (bbsweep BBSWEEP_RESET=1) one word at a time, watching the RTOS
# log through ar_logcat and stopping at the first "crash at" line, since a crashed RTOS reads as a dead gain
# loop, not a kill bit. Prints CRASH plus the crash line and the word it happened on.
PIN=$1; MS=$2; shift 2
export PATH=/local/usr/bin:$PATH LD_LIBRARY_PATH=/local/usr/lib
killall ar_logcat 2>/dev/null; ar_logcat > /tmp/rl.txt 2>&1 &
LC=$!; sleep 1
for w in "$@"; do
    if grep -q "crash at" /tmp/rl.txt; then echo "CRASH before $w"; grep -A3 "crash at" /tmp/rl.txt | head -4; kill $LC; exit 5; fi
    BBSWEEP_RESET=1 BBSWEEP_STOPDEAD=1 BBSWEEP_FP=1 BBSWEEP_P0=1 BBSWEEP_P23=1 ./bbsweep "$PIN" "$MS" 0 "$w"
    rc=$?
    if grep -q "crash at" /tmp/rl.txt; then echo "CRASH during $w"; grep -A3 "crash at" /tmp/rl.txt | head -4; kill $LC; exit 5; fi
    [ $rc = 4 ] && { echo "DEAD (no crash) at $w"; kill $LC; exit 4; }
done
kill $LC; echo DONE
