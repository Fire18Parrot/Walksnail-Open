#!/bin/sh
# cu-cont.sh — continuous-mode test on the RTL8822CU. Run as root: sudo sh cu-cont.sh
# 2.5 MS/s (proven on the EU) and 5 MS/s (the EU could not sustain it) on channel 183.
W=wlan1
DRV=/sys/bus/usb/drivers/rtw88_8822cu
DEV=$(ls $DRV 2>/dev/null | grep ':' | head -1)
cd "${WSDR_DIR:-./wifi-sdr}" || exit 1

ip link set $W down 2>/dev/null
echo "unbinding $DEV"; echo -n "$DEV" > $DRV/unbind
sleep 1

echo "=== 2.5 MS/s continuous, 3 s, AGC ==="
./build/wsdr_cu stream --pid 0xc82c --channel 183 --rate 5 --seconds 3 \
    --path a --out /tmp/cu25 2>&1 | tail -2
ls -l /tmp/cu25.cs16 2>/dev/null

echo "=== 5 MS/s continuous, 2 s, AGC ==="
./build/wsdr_cu stream --pid 0xc82c --channel 183 --rate 4 --seconds 2 \
    --path a --out /tmp/cu5 2>&1 | tail -2
ls -l /tmp/cu5.cs16 2>/dev/null

echo "=== 10 MS/s gapped, 1 s, AGC ==="
./build/wsdr_cu stream --pid 0xc82c --channel 183 --rate 3 --gapped --seconds 1 \
    --path a --out /tmp/cu10g 2>&1 | tail -1
ls -l /tmp/cu10g.cs16 2>/dev/null

chmod 644 /tmp/cu25.cs16 /tmp/cu5.cs16 /tmp/cu10g.cs16 2>/dev/null
echo -n "$DEV" > $DRV/bind
sleep 2
ip link set $W up 2>/dev/null
echo done