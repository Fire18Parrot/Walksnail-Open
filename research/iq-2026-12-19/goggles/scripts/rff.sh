#!/bin/sh
# rff.sh: per-chip RF filter test. Writes a register pair on the sel-7 chip only, checks hold, chain pairs, ccap; restores.
cd /tmp/wo; mkdir -p /tmp/rff; rm -f /tmp/rff/*
/local/usr/bin/rtcmd stop_bb; sleep 1; /local/usr/bin/rtcmd start_bb; sleep 5
./pinlo 0xaaaa6a62 300 & P=$!; sleep 1
echo "== base"; ./rfspi 7 300 0x11 0x12 0x6a 0x6b; ./rfspi 5 300 0x11 0x12 0x6a 0x6b; ./chact 100 3
./wo ccap 0xaaaa6a62 400000 /tmp/rff/base.bin
t() { # name regA regB val stock
  echo "== $1"; ./rfspi 7 0 w $2 $4 $3 $4 | grep -v BAUDR; sleep 0.3; ./chact 100 3
  ./wo ccap 0xaaaa6a62 400000 /tmp/rff/$1.bin
  ./rfspi 7 300 $2 $3; sleep 2; echo "  after 2 s:"; ./rfspi 7 300 $2 $3
  ./rfspi 7 0 w $2 $5 $3 $5 | grep -v BAUDR; sleep 0.5; echo "  restored:"; ./rfspi 7 300 $2 $3; ./chact 100 1
}
t r11b0 0x11 0x12 0xb0 0xc0
t r11d0 0x11 0x12 0xd0 0xc0
t r6aae 0x6a 0x6b 0xae 0xbe
t r6ace 0x6a 0x6b 0xce 0xbe
kill $P 2>/dev/null; wait
echo "== final"; ./rfspi 7 300 0x11 0x12 0x6a 0x6b; ./rfspi 5 300 0x11 0x12 0x6a 0x6b
for f in /tmp/rff/*.bin; do tftp -p -l $f -r ${f##*/} 192.168.3.1 6969; done; echo RFF-END
