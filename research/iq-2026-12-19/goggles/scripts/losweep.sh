#!/bin/sh
# Gain-event captures with the LO pinned at offsets around 5917 MHz, at several BB clock dividers.
cd /tmp/wo; A=0x606320b8; o=$(./wo rd $A | cut -d" " -f2); mkdir -p /tmp/gc; rm -f /tmp/gc/*
for d in ${DIVS:-200 100 70}; do
  echo "losweep div $d" >> /record/wo-hunt.log; sync
  ./wo wr $A $(printf 0x%x $d) >/dev/null; usleep 300000
  for ow in m30:0xdedd1d62 m20:0x89884862 m10:0x33337362 0:0xdedd9d62 p10:0x8988c862 p20:0x3333f362 p30:0xdedd1d63 p40:0x89884863; do
    off=${ow%:*}; w=${ow#*:}; echo "div $d off $off: $(./wo gcap $w 120000 /tmp/gc/gc_${d}_${off}.bin)"
  done
done
./wo wr $A $o >/dev/null; echo "restored $(./wo rd $A)"
