#!/bin/sh
# devourer-mode.sh -- switch the USB dongle (internal micro-USB OTG port) to raw SDR/FPV mode.
#
# Sets USBWIFI_AP=0 so the usbwifi plugin does not touch the dongle with a
# kernel Wi-Fi driver, unloads any loaded wext module, and restarts the plugin
# so USBWIFI_DRIVER (devourer / devourer-rx) may launch on the next plug-in.
#
# Usage: sh /local/plugins/usbwifi/devourer-mode.sh
set -u

DIR=$(cd "$(dirname "$0")" && pwd)
ENVF=/record/usbwifi/usbwifi.env
CTL=/local/plugins/pluginctl

if [ ! -r "$ENVF" ]; then
    echo "devourer-mode: $ENVF not found" >&2
    exit 1
fi

# Stop the AP/STA stack first; the kernel driver cannot be unloaded under a
# live hostapd/wpa_supplicant.
[ -x "$DIR/ap-up.sh" ] && "$DIR/ap-up.sh" stop >/dev/null 2>&1

if grep -q '^USBWIFI_AP=' "$ENVF"; then
    sed -i 's/^USBWIFI_AP=.*/USBWIFI_AP=0/' "$ENVF"
else
    printf 'USBWIFI_AP=0\n' >>"$ENVF"
fi

for m in 88x2cu 8812au 8811au; do
    if lsmod 2>/dev/null | grep -q "^$m "; then
        echo "devourer-mode: rmmod $m"
        rmmod "$m" 2>/dev/null
    fi
done

if [ -x "$CTL" ]; then
    "$CTL" restart usbwifi >/dev/null 2>&1 || "$CTL" start usbwifi >/dev/null 2>&1
fi

echo "devourer-mode: USBWIFI_AP=0; plugin restarted."
echo "Plug the dongle (or replug it) -- USBWIFI_DRIVER will be launched."
