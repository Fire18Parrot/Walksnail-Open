#!/bin/sh
# cu-unbind.sh — free the radio from rtw88 and let your user open it. Run: sudo sh cu-unbind.sh
W=wlan1
DRV=/sys/bus/usb/drivers/rtw88_8822cu
DEV=$(ls $DRV 2>/dev/null | grep ':' | head -1)
[ -z "$DEV" ] && { echo "no rtw88_8822cu interface bound"; exit 1; }
ip link set $W down 2>/dev/null
echo -n "$DEV" > $DRV/unbind
sleep 1
LINE=$(lsusb -d 0bda:c82c | head -1)
BUS=$(echo "$LINE" | awk '{print $2}')
NUM=$(echo "$LINE" | awk '{print $4}' | tr -d ':')
chmod 666 /dev/bus/usb/$BUS/$NUM && echo "radio freed (usb $BUS/$NUM)"
echo "now run:  cd research/dongle-sdr && python3 wsdr_ref8.py --window"
