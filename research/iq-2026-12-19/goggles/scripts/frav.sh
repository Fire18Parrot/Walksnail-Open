#!/bin/sh
# avlive with frame variants after a BB restart; "keep" = stock value. Uploads streams.
cd /tmp/wo; wget -q -O avlive48 http://192.168.3.1:8000/bin/avlive48; chmod +x avlive48
for v in ${VARS:-rx:keep:0x8000 br:0x0200:keep both:0x0200:0x8000}; do n=${v%%:*}; r=${v#*:}; lo=${r%:*}; hi=${r#*:}
  for fw in 5928:0xcdcccc62 5500:0xabaaaa5b; do t=f_${n}_${fw%:*}; w=${fw#*:}
    /local/usr/bin/rtcmd stop_bb; sleep 1; /local/usr/bin/rtcmd start_bb; sleep 2
    AVLIVE_A0LO=$lo AVLIVE_A4HI=$hi AVLIVE_STREAM=1 ./avlive48 $w -1 6 > /tmp/av_$t.bin 2> /tmp/av_$t.txt
    echo "$t: $(grep -E 'frame:' /tmp/av_$t.txt) $(grep track: /tmp/av_$t.txt | tail -1 | sed 's/.*phase err/ph/')"
    tftp -p -l /tmp/av_$t.bin -r av_$t.bin 192.168.3.1 6969; tftp -p -l /tmp/av_$t.txt -r av_$t.txt 192.168.3.1 6969
  done; done
