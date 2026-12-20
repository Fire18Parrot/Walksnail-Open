#!/bin/sh
# Radio stopped; hold 0x370 = bit0 + mode values, snapshot all BB words while held. Bases redirected to RAM.
cd /tmp/wo; L=/record/wo-hunt.log; B=0x60680000; mkdir -p /tmp/h3; rm -f /tmp/h3/*
log() { echo "$*"; echo "h370 $*" >> $L; sync; }
P=$(./wo rd $((B+0xd8)) | cut -d' ' -f2)
S01c=$(./wo rd $((B+0x01c)) | cut -d' ' -f2); S35c=$(./wo rd $((B+0x35c)) | cut -d' ' -f2); S364=$(./wo rd $((B+0x364)) | cut -d' ' -f2); S308=$(./wo rd $((B+0x308)) | cut -d' ' -f2); S340=$(./wo rd $((B+0x340)) | cut -d' ' -f2)
for a in 0x9fa00000 0x9fb00000 0x9fc00000 0x9fd00000 0x9fe00000; do ./wo fill $a 0x100000 0xa5a5a5a5 >/dev/null; done
/local/usr/bin/rtcmd stop_bb; sleep 1; log "bb stopped"
./wo wr $((B+0x01c)) 0x9fc00000 >/dev/null; ./wo wr $((B+0x35c)) 0x9fd00000 >/dev/null; ./wo wr $((B+0x364)) 0x9fe00000 >/dev/null; ./wo wr $((B+0x308)) 0x9fa00000 >/dev/null; ./wo wr $((B+0x340)) 0x9fb00000 >/dev/null
./wo msnap $P 20 /tmp/h3/base.bin >/dev/null
for v in 0x1 0x8001 0x6001 0x2001 0x4001; do
  log "holding $v"; ./wo wr $((B+0x370)) $v >/dev/null; usleep 20000
  ./wo msnap $P 20 /tmp/h3/h_$v.bin >/dev/null; log "snap ok $v"
  ./wo wr $((B+0x370)) 0 >/dev/null; usleep 20000
done
for a in 0x9fa00000 0x9fb00000 0x9fc00000 0x9fd00000 0x9fe00000; do log "buf $a $(./wo cnt $a 0x100000 0xa5a5a5a5 | tail -1)"; done
./wo wr $((B+0x01c)) $S01c >/dev/null; ./wo wr $((B+0x35c)) $S35c >/dev/null; ./wo wr $((B+0x364)) $S364 >/dev/null; ./wo wr $((B+0x308)) $S308 >/dev/null; ./wo wr $((B+0x340)) $S340 >/dev/null
/local/usr/bin/rtcmd start_bb; log "restored"
for f in /tmp/h3/*.bin; do tftp -p -l $f -r ${f##*/} 192.168.3.1 6969; done
