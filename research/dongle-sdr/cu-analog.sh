#!/bin/sh
# cu-analog.sh — analog raw-IQ test on the RTL8812CU. Run as root: sudo sh cu-analog.sh
# Unbinds rtw88, runs our receiver on the CU (pid 0xc812), captures AGC and fixed-gain,
# then rebinds rtw88. VTX is expected on ~5917 MHz (5 GHz channel 183).
W=wlan1
DRV=/sys/bus/usb/drivers/rtw88_8822cu
DEV=$(ls /sys/bus/usb/drivers/rtw88_8822cu/ 2>/dev/null | grep ":" | head -1)
cd "${WSDR_DIR:-./wifi-sdr}" || exit 1

ip link set $W down 2>/dev/null
echo "unbinding $DEV"; echo -n "$DEV" > $DRV/unbind
sleep 1

echo "=== marker (chip identity) ==="
./build/wsdr_cu marker --pid 0xc82c 2>&1 | tail -2

echo "=== 20 MS/s gapped, AGC, channel 183 ==="
./build/wsdr_cu stream --pid 0xc82c --channel 183 --rate 2 --gapped --seconds 1 \
    --path a --out /tmp/cu_agc 2>&1 | grep -o '"rms_a":[0-9.]*' | tail -1
ls -l /tmp/cu_agc.cs16 2>/dev/null

echo "=== 20 MS/s gapped, fixed gain igi 0, channel 183 ==="
./build/wsdr_cu stream --pid 0xc82c --channel 183 --rate 2 --gapped --igi 0 --no-cca --seconds 1 \
    --path a --out /tmp/cu_ig0 2>&1 | grep -o '"rms_a":[0-9.]*' | tail -1
ls -l /tmp/cu_ig0.cs16 2>/dev/null

echo "=== 20 MS/s gapped, fixed gain igi 32, channel 183 ==="
./build/wsdr_cu stream --pid 0xc82c --channel 183 --rate 2 --gapped --igi 32 --no-cca --seconds 1 \
    --path a --out /tmp/cu_ig32 2>&1 | grep -o '"rms_a":[0-9.]*' | tail -1
ls -l /tmp/cu_ig32.cs16 2>/dev/null

echo "=== rebinding rtw88 ==="
chmod 644 /tmp/cu_*.cs16 2>/dev/null
echo -n "$DEV" > $DRV/bind
sleep 2
ip link set $W up 2>/dev/null
iw dev $W info 2>/dev/null | sed -n '1,4p'