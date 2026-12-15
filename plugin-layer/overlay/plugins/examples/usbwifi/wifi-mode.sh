#!/bin/sh
# wifi-mode.sh -- switch the USB dongle (internal micro-USB OTG port) to Wi-Fi (client/AP) mode.
#
# Sets USBWIFI_AP=1 so the usbwifi plugin loads the wext kernel driver for the
# attached dongle (88x2cu.ko for RTL8812CU/8822CU, 8811au/8812au for AU-class)
# and brings up the captive-portal setup AP or rejoins the saved network.
# Unloads any kernel module left over from a previous mode and restarts the
# plugin so it re-reads usbwifi.env.
#
# Usage: sh /local/plugins/usbwifi/wifi-mode.sh
set -u

DIR=$(cd "$(dirname "$0")" && pwd)
ENVF=/record/usbwifi/usbwifi.env
CTL=/local/plugins/pluginctl

if [ ! -r "$ENVF" ]; then
    echo "wifi-mode: $ENVF not found" >&2
    exit 1
fi

# Tear down the AP/STA stack before unloading the driver (ap-up stop also
# kills leftover wpa_supplicant/udhcpc from a failed rejoin).
[ -x "$DIR/ap-up.sh" ] && "$DIR/ap-up.sh" stop >/dev/null 2>&1

if grep -q '^USBWIFI_AP=' "$ENVF"; then
    sed -i 's/^USBWIFI_AP=.*/USBWIFI_AP=1/' "$ENVF"
else
    printf 'USBWIFI_AP=1\n' >>"$ENVF"
fi

for m in 88x2cu 8812au 8811au; do
    if lsmod 2>/dev/null | grep -q "^$m "; then
        echo "wifi-mode: rmmod $m"
        rmmod "$m" 2>/dev/null
    fi
done

if [ -x "$CTL" ]; then
    "$CTL" restart usbwifi >/dev/null 2>&1 || "$CTL" start usbwifi >/dev/null 2>&1
fi

echo "wifi-mode: USBWIFI_AP=1; plugin restarted."
echo "Plug the dongle (or replug it) -- look for 'AnalogAvatar-Setup' or the saved network."
