#!/bin/sh
PATH=$PATH:/local/usr/bin:/tmp/wo; cd /tmp/wo; mkdir -p s2; rm -f s2/*
cap() { f=$1; w=$2
  ./bbcap 0x40c 2097152 30 > s2/$f.bin 2> s2/$f.txt & sleep 0.01
  rtcmd sdk_obs 500 quiet 0xd0=$w 0xd4=$w 0xd8=$w 0xe8=$w 0xf8=$w >/dev/null; wait; sleep 0.7; }
cap 5909 0xbbbb7b62
cap 5925 0x0000c062
cap 5917 0xdddd9d62
cap 5500 0xaaaaaa5b
cat s2/*.txt; echo done
