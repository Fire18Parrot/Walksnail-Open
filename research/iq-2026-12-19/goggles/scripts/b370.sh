#!/bin/sh
# For each 0x370 bit 1..31: snapshot all BB words (20 rounds) with the bit clear, then held; upload both.
mkdir -p /tmp/wo /tmp/b3; cd /tmp/wo; wget -q -O wo http://192.168.3.1:8000/wo; chmod +x wo; rm -f /tmp/b3/*
B=0x60680370; P=$(./wo rd 0x606800d8 | cut -d' ' -f2); O=$(./wo rd $B | cut -d' ' -f2); echo "pin $P 370 $O"
echo "b370 start" >> /record/wo-hunt.log; sync
for b in $(seq 1 31); do
  v=$(printf 0x%x $(( (1 << b) | O ))); echo "b370 bit $b" >> /record/wo-hunt.log; sync
  ./wo msnap $P 20 /tmp/b3/a_$b.bin >/dev/null; ./wo wr $B $v >/dev/null; usleep 20000
  ./wo msnap $P 20 /tmp/b3/b_$b.bin >/dev/null; ./wo wr $B $O >/dev/null; usleep 20000
done
echo "b370 done" >> /record/wo-hunt.log; sync
for f in /tmp/b3/*.bin; do tftp -p -l $f -r ${f##*/} 192.168.3.1 6969; done
