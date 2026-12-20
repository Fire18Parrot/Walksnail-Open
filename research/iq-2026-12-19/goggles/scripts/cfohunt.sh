#!/bin/sh
# Snapshot all BB words with the LO pinned at offsets around the VTX (5917) and far away; upload to PC.
mkdir -p /tmp/wo /tmp/ch; cd /tmp/wo; wget -q -O wo http://192.168.3.1:8000/wo; chmod +x wo; rm -f /tmp/ch/*
for r in 1 2; do
for ow in m12:0xabaa6a62 m8:0xbcbb7b62 m4:0xcdcc8c62 m2:0x55559562 0:0xdedd9d62 p2:0x6666a662 p4:0xefeeae62 p8:0x0000c062 p12:0x1111d162 far:0xabaaaa5b; do
  o=${ow%:*}; w=${ow#*:}; echo "$r $o $(./wo msnap $w 500 /tmp/ch/ms_${o}_$r.bin)"
done; done
for f in /tmp/ch/*.bin; do tftp -p -l $f -r ${f##*/} 192.168.3.1 6969; done
