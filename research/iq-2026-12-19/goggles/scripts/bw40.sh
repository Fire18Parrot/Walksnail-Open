#!/bin/sh
# 40 MHz mode (slot_bw 5) + BB clock divider. Needs a power-cycle afterwards to leave 40 MHz mode.
cd /tmp/wo; A=0x606320b8
echo "bw40 start" >> /record/wo-hunt.log; sync
echo "before: $(./wo rd 0x60680150) $(./wo rd 0x606800a4)"
rtcmd slave capture 1 5927 5 6 4 5 0 0 0 0; sleep 2
echo "after:  $(./wo rd 0x60680150) $(./wo rd 0x606800a4)"
for d in 200 100; do
  ./wo wr $A $(printf 0x%x $d) >/dev/null; usleep 300000
  echo "div $d gper: $(./wo gper 1500000 500 | tr '\n' ' ')"
  ./wo gcap 0x8888c862 120000 /tmp/gc40_$d.bin > /tmp/gc40_$d.txt & p=$!; sleep 4; kill $p 2>/dev/null; ./wo wr 0x606800d8 0x8888c862 >/dev/null; echo "div $d gcap: $(cat /tmp/gc40_$d.txt)"
  AVLIVE_STREAM=1 AVLIVE_GRP_US=$([ $d = 200 ] && echo 1.5 || echo 1.0) ./avlive48 0x8888c862 -1 8 > /tmp/av40_$d.bin 2> /tmp/av40_$d.txt
  echo "div $d avlive: $(grep track: /tmp/av40_$d.txt | tail -2 | sed 's/.*phase err/ph/' | tr '\n' ' ')"
  ./wo wr $A 0xc8 >/dev/null; usleep 200000
done
echo "final $(./wo rd $A)"
