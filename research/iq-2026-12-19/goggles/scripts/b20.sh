#!/bin/sh
# b20.sh: ccap captures, stock 0x1fc vs bit 20 cleared (0x43000000), alternating twice. Restores 0x1fc.
cd /tmp/wo; mkdir -p /tmp/b20; rm -f /tmp/b20/*
rtcmd stop_bb; sleep 1; rtcmd start_bb; sleep 5
B=$(./wo rd 0x606801fc | cut -d' ' -f2); echo "B $B"; [ "$B" = 0x43300000 ] || { echo UNEXPECTED; exit 1; }
for r in 1 2; do
  ./wo ccap 0xaaaa6a62 400000 /tmp/b20/stock$r.bin
  echo "b20 test 0x1fc -> 43000000" >> /record/wo-hunt.log; sync
  ./wo wr 0x606801fc 0x43000000 >/dev/null; sleep 0.3
  ./wo ccap 0xaaaa6a62 400000 /tmp/b20/b20clr$r.bin
  echo "b20 restore $B" >> /record/wo-hunt.log; sync
  ./wo wr 0x606801fc $B >/dev/null; sleep 0.5
done
./wo rd 0x606801fc
for f in /tmp/b20/*.bin; do tftp -p -l $f -r ${f##*/} 192.168.3.1 6969; done; echo B20-END
