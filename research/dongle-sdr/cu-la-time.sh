#!/bin/sh
# cu-la-time.sh — how long does one LA capture take over USB? Run: sudo sh cu-la-time.sh
W=wlan1; DRV=/sys/bus/usb/drivers/rtw88_8822cu
DEV=$(ls $DRV 2>/dev/null | grep ':' | head -1)
ip link set $W down 2>/dev/null
echo -n "$DEV" > $DRV/unbind
sleep 1
cd "${DEVOURER_DIR:-./devourer}" || exit 1
for n in 2048 4096 8192 16384; do
  t0=$(date +%s%N)
  timeout 20 env DEVOURER_LA_CAPTURE=cca/20M/dma0/port:0x880/t200 \
    DEVOURER_LA_OUT=/tmp/la_$n.bin DEVOURER_LA_MAX=$n ./build/rxdemo >/tmp/la_$n.log 2>&1
  t1=$(date +%s%N)
  echo "MAX=$n  $(( (t1-t0)/1000000 )) ms  size=$(stat -c%s /tmp/la_$n.bin 2>/dev/null)  $(grep -o '"ev":"la[^,]*' /tmp/la_$n.log | head -1)"
done
chmod 644 /tmp/la_*.bin 2>/dev/null
echo -n "$DEV" > $DRV/bind
sleep 2
ip link set $W up 2>/dev/null
echo done
