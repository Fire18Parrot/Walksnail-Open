#!/bin/sh
# swap-driver.sh -- activate /record/usbwifi/mods/88x2cu.ko.new.
# Runs detached on the goggles; the SSH/Wi-Fi link drops during the swap.
L=/record/usbwifi/swap.log
{
    echo "=== swap start $(date 2>/dev/null) ==="
    mv /record/usbwifi/mods/88x2cu.ko.new /record/usbwifi/mods/88x2cu.ko
    sync
    md5sum /record/usbwifi/mods/88x2cu.ko

    killall wpa_supplicant udhcpc hostapd dnsmasq 2>/dev/null
    sleep 1
    ifconfig wlan0 down 2>/dev/null
    sleep 1
    rmmod 88x2cu
    echo "rmmod rc=$?"
    sleep 2
    insmod /record/usbwifi/mods/88x2cu.ko
    echo "insmod rc=$?"
    sleep 10
    ifconfig wlan0 up
    /local/plugins/usbwifi/apply-creds.sh /record/usbwifi/creds.env
    echo "apply rc=$?"
    /record/fbmirror/iwstats_test wlan0
    echo "iwstats rc=$?"
    /local/plugins/usbwifi/fbmirror-up.sh
    echo "=== swap done $(date 2>/dev/null) ==="
} >>"$L" 2>&1
