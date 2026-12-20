#!/bin/sh
# Enable gates (no probe), verify the system is alive, then optionally probe. GATES, PROBE (optional).
cd /tmp/wo; L=/record/wo-hunt.log
log() { echo "mapgate2 $*" >> $L; sync; echo "$*"; }
for g in $GATES; do a=${g%%:*}; v=${g#*:}; o=$(./wo rd $a | cut -d' ' -f2); log "gate $a $o -> $v"; ./wo wr $a $v >/dev/null; usleep 200000; log "gate $a written, alive"; done
[ -n "$PROBE" ] || exit 0
for p in $PROBE; do log "probe $p now"; ./wo rd $p 4; log "probe $p survived"; done
