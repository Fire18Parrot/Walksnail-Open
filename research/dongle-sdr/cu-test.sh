#!/bin/sh
# cu-test.sh — verify the RTL8812CU on both paths. Run as root:  sudo sh cu-test.sh
# 1) rtw88 monitor mode on a 5 GHz channel (OpenIPC / RubyFPV receive path)
# 2) unbind rtw88, run our raw-IQ receiver (analog path), rebind
# Restores managed mode and the driver at the end.

W=wlan1
DRV=/sys/bus/usb/drivers/rtw88_8822cu
DEV=1-3

echo "=== 1. monitor mode, 5 GHz channel 149 ==="
ip link set $W down 2>/dev/null
iw dev $W set type monitor 2>&1
ip link set $W up
iw dev $W set channel 149 20MHz 2>&1
iw dev $W info | sed -n '1,7p'
echo "-- 6 s capture, any 802.11 frames --"
timeout 6 tcpdump -i $W -e -nn -c 10 2>&1 | tail -12
echo "-- channel 36 --"
iw dev $W set channel 36 20MHz 2>&1
timeout 3 tcpdump -i $W -e -nn -c 3 2>&1 | tail -4
ip link set $W down
iw dev $W set type managed 2>&1
ip link set $W up

echo
echo "=== 2. raw IQ (wsdr_cu, pid 0xc812) ==="
ip link set $W down 2>/dev/null
echo -n $DEV > $DRV/unbind
sleep 1
cd "${WSDR_DIR:-./wifi-sdr}" || exit 1
echo "-- marker --"
./build/wsdr_cu marker --pid 0xc812 2>&1 | tail -2
echo "-- 20 MS/s gapped capture, channel 183 --"
./build/wsdr_cu stream --pid 0xc812 --channel 183 --rate 2 --gapped --seconds 1 --path a --out /tmp/cu1 2>&1 | tail -1
ls -l /tmp/cu1.cs16 2>/dev/null

echo "-- rebinding rtw88 --"
echo -n $DEV > $DRV/bind
sleep 2
ip link set $W up 2>/dev/null
iw dev $W info 2>/dev/null | sed -n '1,5p'
