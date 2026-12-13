#!/bin/sh
# load-driver.sh -- make sure a wext kernel driver is loaded for the plugged
# RTL88xx USB dongle and that a wlan* netdev exists.
#
# ap-up.sh loads the module for the setup-AP flow; the STA/rejoin flow
# (apply-creds.sh) needs exactly the same thing on a cold boot, when no
# 88x2cu/8812au/8811au module has been insmod'ed yet.
#
# stdout: the interface name (e.g. wlan0) on success, nothing on failure.
# No-op when a wlan* already exists.  Log: /record/usbwifi/driver-load.log
#
# # DEFER: runs on device (busybox ash, kernel 4.9.38).

OUT=/record/usbwifi
LOG="$OUT/driver-load.log"
DIR=$(cd "$(dirname "$0")" && pwd)

log() { echo "[$(date '+%H:%M:%S' 2>/dev/null || echo ts)] $*" >>"$LOG"; }

existing() {
    for n in /sys/class/net/wlan*; do
        [ -e "$n" ] || continue
        basename "$n"
        return 0
    done
    return 1
}

if IF=$(existing); then
    echo "$IF"
    exit 0
fi

# module choice by USB id -- keep in sync with ap-up.sh find_ko()
ids=$(for d in /sys/bus/usb/devices/*; do
        [ -r "$d/idVendor" ] && echo "$(cat "$d/idVendor"):$(cat "$d/idProduct")"
      done)
mods="8812au 8811au"
for id in $ids; do
    case "$id" in
        0bda:c82c|0bda:c812) mods="88x2cu" ;;
        0bda:0811|0bda:0820|0bda:0821|0bda:0823|0bda:8822|0bda:a811|\
        2357:011e|2357:011f|2357:0120|0411:0242|0411:029b|04bb:0953|\
        056e:4007|056e:400e|056e:400f|0846:9052|0e66:0023|2001:3314|\
        2001:3318|2019:ab32|20f4:804b|3823:6249|7392:a811|7392:a812|\
        7392:a813|7392:b611) mods="8811au" ;;
    esac
done

KOS=""
for m in $mods; do
    for p in "$DIR/$m.ko" "/record/usbwifi/$m.ko" "/record/usbwifi/mods/$m.ko"; do
        [ -r "$p" ] && { KOS="$KOS $p"; break; }
    done
done
if [ -z "$KOS" ]; then
    log "no kernel module found for ids: $ids"
    exit 1
fi

for KO in $KOS; do
    log "insmod $KO"
    insmod "$KO" >>"$LOG" 2>&1 || { log "insmod $KO failed"; exit 1; }
done

i=0
while [ $i -lt 20 ]; do
    if IF=$(existing); then
        log "interface $IF up"
        echo "$IF"
        exit 0
    fi
    sleep 1
    i=$((i + 1))
done
log "no wlan* appeared after insmod"
exit 1
