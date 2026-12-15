#!/bin/sh
# scene.sh NAME: three 2.3 s captures of 0x40c with the LO pinned to 5925 MHz, firmware running
cd /tmp/wo; mkdir -p sc; for i in 1 2 3; do ./bbcap 0x40c 8388608 0 0x0000c062 > sc/$1_$i.bin 2> sc/$1_$i.txt; done
/local/usr/bin/rtcmd wr_reg 0x606800f8 0x5555955f >/dev/null; cat sc/$1_*.txt
