#!/bin/sh
# cu-rebind.sh — give the radio back to rtw88. Run: sudo sh cu-rebind.sh
W=wlan1
DRV=/sys/bus/usb/drivers/rtw88_8822cu
pkill -f '[w]sdr_ref8.py'; pkill -f '[w]sdr_cu stream'; sleep 1
LINE=$(lsusb -d 0bda:c82c | head -1)
BUS=$(echo "$LINE" | awk '{print $2}')
NUM=$(echo "$LINE" | awk '{print $4}' | tr -d ':')
chmod 600 /dev/bus/usb/$BUS/$NUM 2>/dev/null
DEV=$(ls $DRV 2>/dev/null | grep ':' | head -1)
# after unbind the interface is gone only in the driver sense; rebind by the original name
for d in /sys/bus/usb/devices/*/idProduct; do
  p=$(cat $d); v=$(cat ${d%/*}/idVendor)
  [ "$v" = 0bda ] && [ "$p" = c82c ] && for i in ${d%/*}/*; do
    [ -d "$i" ] || continue
    case "$(basename $i)" in *:1.*) echo -n "$(basename $i)" > $DRV/bind 2>/dev/null;; esac
  done
done
sleep 2
ip link set $W up 2>/dev/null
echo "rebound: $(iw dev $W info 2>/dev/null | sed -n '2p')"
