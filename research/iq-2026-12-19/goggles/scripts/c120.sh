#!/bin/sh
# c120.sh: ccap captures, stock 0x120 vs init-table value (0x58708098), alternating twice. Restores 0x120.
cd /tmp/wo; mkdir -p /tmp/c120; rm -f /tmp/c120/*
rtcmd stop_bb; sleep 1; rtcmd start_bb; sleep 5
B=$(./wo rd 0x60680120 | cut -d' ' -f2); echo "B $B"; [ "$B" = 0x54606c78 ] || { echo UNEXPECTED; exit 1; }
for r in 1 2; do
  ./wo ccap 0xaaaa6a62 400000 /tmp/c120/stock$r.bin
  echo "c120 test 0x1fc -> 43000000" >> /record/wo-hunt.log; sync
  ./wo wr 0x60680120 0x58708098 >/dev/null; sleep 0.3
  ./wo ccap 0xaaaa6a62 400000 /tmp/c120/c120clr$r.bin
  echo "c120 restore $B" >> /record/wo-hunt.log; sync
  ./wo wr 0x60680120 $B >/dev/null; sleep 0.5
done
./wo rd 0x60680120
for f in /tmp/c120/*.bin; do tftp -p -l $f -r ${f##*/} 192.168.3.1 6969; done; echo B20-END
