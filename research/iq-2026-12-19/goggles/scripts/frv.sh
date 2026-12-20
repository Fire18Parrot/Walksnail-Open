#!/bin/sh
# Frame-duration variants: does the LO pin still tune? msnap gain words in-band (5913) vs far (5500).
cd /tmp/wo; /local/usr/bin/rtcmd stop_bb; sleep 1; /local/usr/bin/rtcmd start_bb; sleep 2
A0=$(./wo rd 0x606800a0 | cut -d' ' -f2); A4=$(./wo rd 0x606800a4 | cut -d' ' -f2); echo "stock a0 $A0 a4 $A4"
a0lo() { printf 0x%04x%04x $(( ($A0 >> 16) & 0xffff )) $1; }
a4hi() { printf 0x%04x%04x $1 $(( $A4 & 0xffff )); }
for v in stock:$A0:$A4 br:$(a0lo 0x0200):$A4 rx8000:$A0:$(a4hi 0x8000) rx6000:$A0:$(a4hi 0x6000) rx5000:$A0:$(a4hi 0x5000) both:$(a0lo 0x0200):$(a4hi 0x8000) br800:$(a0lo 0x0800):$A4 br_rx6:$(a0lo 0x0800):$(a4hi 0x6000); do
  n=${v%%:*}; r=${v#*:}; a0=${r%:*}; a4=${r#*:}
  ./wo wr 0x606800a0 $a0 >/dev/null; ./wo wr 0x606800a4 $a4 >/dev/null; usleep 300000
  ./wo msnap 0xcdcc8c62 300 /tmp/fv_in.bin 0x408 0x414 >/dev/null; ./wo msnap 0xabaaaa5b 300 /tmp/fv_far.bin 0x408 0x414 >/dev/null
  ./wo wr 0x606800a0 $A0 >/dev/null; ./wo wr 0x606800a4 $A4 >/dev/null; usleep 300000
  tftp -p -l /tmp/fv_in.bin -r fv_${n}_in.bin 192.168.3.1 6969; tftp -p -l /tmp/fv_far.bin -r fv_${n}_far.bin 192.168.3.1 6969
  echo "$n a0 $a0 a4 $a4"
done
