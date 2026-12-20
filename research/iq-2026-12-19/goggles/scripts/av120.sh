#!/bin/sh
# av120.sh: avlive A/B, stock 0x120 vs init-table value (0x58708098), avlive48 and avlive96, radio restart before each.
cd /tmp/wo; R=0x60680120
for b in avlive48 avlive96; do [ -x $b ] || { wget -q -O $b http://192.168.3.1:8000/bin/$b; chmod +x $b; }; done
B=$(./wo rd $R | cut -d" " -f2); [ "$B" = 0x54606c78 ] || { echo "UNEXPECTED $B"; exit 1; }
run() { # name bin value
  /local/usr/bin/rtcmd stop_bb; sleep 1; /local/usr/bin/rtcmd start_bb; sleep 4
  if [ $3 != $B ]; then echo "av120 $1 0x1fc -> $3" >> /record/wo-hunt.log; sync; ./wo wr $R $3 >/dev/null; usleep 300000; fi
  AVLIVE_STREAM=1 ./$2 0x8888c862 -1 8 > /tmp/av_$1.bin 2> /tmp/av_$1.txt
  ./wo wr $R $B >/dev/null; echo "av120 restore $B" >> /record/wo-hunt.log; sync; usleep 300000
  echo "$1: $(wc -c < /tmp/av_$1.bin) bytes; $(grep -E 'acquired|track:' /tmp/av_$1.txt | tail -2 | tr '\n' ' ') 1fc=$(./wo rd $R | cut -d' ' -f2)"
  tftp -p -l /tmp/av_$1.bin -r av_$1.bin 192.168.3.1 6969; rm -f /tmp/av_$1.bin
}
run s48a avlive48 $B; run c48a avlive48 0x58708098
run s96a avlive96 $B; run c96a avlive96 0x58708098
run s48b avlive48 $B; run c48b avlive48 0x58708098
echo AVB-END
