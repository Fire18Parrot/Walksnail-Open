#!/bin/sh
# sram.sh: memsnap of the BB SRAM 0x30140000-0x301cffff, 4 snapshots 100 ms apart, LO pinned at the VTX and far.
cd /tmp/wo; mkdir -p /tmp/sram; rm -f /tmp/sram/*
/local/usr/bin/rtcmd stop_bb; sleep 1; /local/usr/bin/rtcmd start_bb; sleep 5
for c in vtx:0xaaaa6a62 far:0xaaaaaa5b; do n=${c%%:*}
  ./pinlo ${c#*:} 10 & P=$!; sleep 2
  ./memsnap 0x30140000 0x90000 4 100 > /tmp/sram/$n.bin
  wait $P
  tftp -p -l /tmp/sram/$n.bin -r $n.bin 192.168.3.1 6969; rm /tmp/sram/$n.bin
done; echo SRAM-END
