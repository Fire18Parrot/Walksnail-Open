#!/bin/sh
cd /tmp/wo; wget -q -O pwr http://192.168.3.1:8000/bin/pwr; chmod +x pwr
/local/usr/bin/rtcmd stop_bb; sleep 1; /local/usr/bin/rtcmd start_bb; sleep 5
./wo rd 0x60680230
./pwr -1 1000
echo "pwr 0x230 bit7 hold clear" >> /record/wo-hunt.log; sync
./pwr 0 1000; ./wo rd 0x60680230
echo "pwr 0x230 bit7 hold set" >> /record/wo-hunt.log; sync
./pwr 1 1000; ./wo rd 0x60680230
./pwr -1 1000
echo PWR-END
