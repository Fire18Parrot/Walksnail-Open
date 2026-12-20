#!/bin/sh
# 0x370 bit 0 with every DDR-pointing BB base redirected to marked buffers. MODE=run (BB running) or stop (rtcmd stop_bb).
cd /tmp/wo; L=/record/wo-hunt.log; B=0x60680000
log() { echo "$*"; echo "t370 $*" >> $L; sync; }
S01c=$(./wo rd $((B+0x01c)) | cut -d' ' -f2); S35c=$(./wo rd $((B+0x35c)) | cut -d' ' -f2); S364=$(./wo rd $((B+0x364)) | cut -d' ' -f2); S308=$(./wo rd $((B+0x308)) | cut -d' ' -f2); S340=$(./wo rd $((B+0x340)) | cut -d' ' -f2)
log "mode ${MODE:-run} sram=${SRAM:-0} saved 01c=$S01c 35c=$S35c 364=$S364 308=$S308 340=$S340"
for a in 0x9fa00000 0x9fb00000 0x9fc00000 0x9fd00000 0x9fe00000; do ./wo fill $a 0x100000 0xa5a5a5a5 >/dev/null; done
[ "${MODE:-run}" = stop ] && { /local/usr/bin/rtcmd stop_bb; sleep 1; log "bb stopped"; }
./wo wr $((B+0x01c)) 0x9fc00000 >/dev/null; ./wo wr $((B+0x35c)) 0x9fd00000 >/dev/null; ./wo wr $((B+0x364)) 0x9fe00000 >/dev/null
[ "${SRAM:-0}" = 1 ] && { ./wo wr $((B+0x308)) 0x9fa00000 >/dev/null; ./wo wr $((B+0x340)) 0x9fb00000 >/dev/null; }
usleep 200000
for a in 0x9fa00000 0x9fb00000 0x9fc00000 0x9fd00000 0x9fe00000; do log "pre $a $(./wo cnt $a 0x100000 0xa5a5a5a5 | tail -1)"; done
log "SETTING 0x370 bit0 now"
./wo wr $((B+0x370)) 0x1 >/dev/null; usleep 50000; ./wo wr $((B+0x370)) 0x0 >/dev/null
log "survived bit0 pulse"
usleep 100000
for a in 0x9fa00000 0x9fb00000 0x9fc00000 0x9fd00000 0x9fe00000; do log "post $a $(./wo cnt $a 0x100000 0xa5a5a5a5 | tail -1)"; ./wo cnt $a 0x100000 0xa5a5a5a5 | head -8; done
./wo wr $((B+0x01c)) $S01c >/dev/null; ./wo wr $((B+0x35c)) $S35c >/dev/null; ./wo wr $((B+0x364)) $S364 >/dev/null; ./wo wr $((B+0x308)) $S308 >/dev/null; ./wo wr $((B+0x340)) $S340 >/dev/null
[ "${MODE:-run}" = stop ] && /local/usr/bin/rtcmd start_bb
log "restored"
