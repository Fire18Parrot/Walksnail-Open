#!/bin/sh
# Enable clock gates, then read one word of a block that hangs when gated. Logs each step to SD first.
# GATES="addr:value ..." (written in order), PROBE=address. Gates are restored after a successful read.
cd /tmp/wo; L=/record/wo-hunt.log
log() { echo "$*"; echo "mapgate $*" >> $L; sync; }
SAVE=""
for g in $GATES; do a=${g%%:*}; v=${g#*:}; o=$(./wo rd $a | cut -d' ' -f2); SAVE="$SAVE $a:$o"; log "gate $a $o -> $v"; ./wo wr $a $v >/dev/null; done
usleep 100000
log "probe $PROBE now"
./wo rd $PROBE 4
log "probe $PROBE survived"
./wo rd $PROBE 64 > /tmp/probe.txt; cat /tmp/probe.txt | head -64
for g in $SAVE; do ./wo wr ${g%%:*} ${g#*:} >/dev/null; done
log "gates restored"
