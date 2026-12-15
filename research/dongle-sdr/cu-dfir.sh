#!/bin/sh
# cu-dfir.sh — capture 20/10 MS/s gapped with the DFIR fix. Run: sudo sh cu-dfir.sh
W=wlan1; DRV=/sys/bus/usb/drivers/rtw88_8822cu
DEV=$(ls $DRV 2>/dev/null | grep ':' | head -1)
ip link set $W down 2>/dev/null
echo -n "$DEV" > $DRV/unbind
sleep 1
cd "${WSDR_DIR:-./wifi-sdr}" || exit 1
./build/wsdr_cu stream --pid 0xc82c --channel 183 --rate 2 --gapped --seconds 1 --path a --out /tmp/df20 2>&1 | grep -o '"banks":[0-9]*\|"error":"[^"]*"' | head -2
./build/wsdr_cu stream --pid 0xc82c --channel 183 --rate 3 --gapped --seconds 1 --path a --out /tmp/df10 2>&1 | grep -o '"banks":[0-9]*\|"error":"[^"]*"' | head -2
ls -l /tmp/df20.cs16 /tmp/df10.cs16 2>/dev/null
chmod 644 /tmp/df20.cs16 /tmp/df10.cs16 2>/dev/null
echo -n "$DEV" > $DRV/bind
sleep 2
ip link set $W up 2>/dev/null
echo done
