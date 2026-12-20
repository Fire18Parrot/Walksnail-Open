#!/bin/sh
cd /tmp/wo; wget -q -O pwr http://192.168.3.1:8000/bin/pwr; chmod +x pwr
./pinlo 0xaaaa6a62 12 & sleep 1
echo DUMP; for k in 1 2 3; do ./wo dump 0x60680460 0xc0 2>/dev/null || for a in $(seq 0x460 4 0x51c); do printf "%x " $a; ./wo rd $(printf 0x%x $((0x60680000+a))) | cut -d' ' -f2; done | tr '\n' ' '; echo; done
echo "pwr2 toggle 0x230 bit7 clear->set" >> /record/wo-hunt.log; sync
O=$(./wo rd 0x60680230 | cut -d' ' -f2); ./wo wr 0x60680230 $(printf 0x%x $((O & ~0x80))) >/dev/null; usleep 2000; ./wo wr 0x60680230 $O >/dev/null
for a in 0x470 0x480 0x490 0x498 0x4a0 0x4f0 0x504; do printf "$a "; ./wo rd $(printf 0x%x $((0x60680000+a))) | cut -d' ' -f2; done
wait
./pwr 0 1000; ./wo rd 0x60680230; echo PWR2-END
