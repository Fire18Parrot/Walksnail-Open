#!/bin/sh
# cu-la-time2.sh — real LA cycle time (bring-up + arm delay + capture + readback). Run: sudo sh cu-la-time2.sh
W=wlan1; DRV=/sys/bus/usb/drivers/rtw88_8822cu
DEV=$(ls $DRV 2>/dev/null | grep ':' | head -1)
ip link set $W down 2>/dev/null
echo -n "$DEV" > $DRV/unbind
sleep 1
cd "${DEVOURER_DIR:-./devourer}" || exit 1
run_one() {   # $1 = MAX, $2 = arm delay ms
  n=$1; d=$2
  rm -f /tmp/x.bin /tmp/x.log
  t0=$(date +%s%N)
  DEVOURER_LA_DELAY_MS=$d DEVOURER_LA_CAPTURE=cca/20M/dma0/port:0x880/t200 \
    DEVOURER_LA_OUT=/tmp/x.bin DEVOURER_LA_MAX=$n ./build/rxdemo >/tmp/x.log 2>&1 &
  pid=$!
  want=$((32 + n*8))
  for i in $(seq 1 600); do
    sz=$(stat -c%s /tmp/x.bin 2>/dev/null || echo 0)
    [ "$sz" = "$want" ] && break
    sleep 0.02
  done
  t1=$(date +%s%N)
  kill $pid 2>/dev/null; wait $pid 2>/dev/null
  echo "MAX=$n delay=${d}ms  file ready after $(( (t1-t0)/1000000 )) ms"
}
run_one 2048 100
run_one 2048 2000
run_one 8192 100
run_one 16384 100
chmod 644 /tmp/x.bin 2>/dev/null
echo -n "$DEV" > $DRV/bind
sleep 2
ip link set $W up 2>/dev/null
echo done
