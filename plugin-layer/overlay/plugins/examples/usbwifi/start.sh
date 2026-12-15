#!/bin/sh
# usbwifi -- detect an RTL8812xU USB Wi-Fi / SDR dongle on the goggles' internal
# micro-USB OTG port (the only OTG-capable port; the outside USB-C is video
# only). DWC3 dual-role; host mode is cable-driven by the OTG adapter. Logs
# what enumerates. This is the groundwork for userspace
# WFB (OpenIPC / RubyFPV) reception via the `devourer` libusb driver -- no
# kernel driver is needed or possible here (no kernel build env on device).
#
# Everything is logged to the SD card so it survives the micro-USB port switching to
# host mode (which drops the RNDIS link to the PC).
#
# Overrides (env, $PLUGIN_DATA/usbwifi.env, or /record/usbwifi/usbwifi.env):
#   USBWIFI_SECS     how long to watch (default 0 = forever; plugin keeps
#                    running so a dongle plugged later is still caught)
#   USBWIFI_POLL_MS  poll interval (default 1000)
#   USBWIFI_DRIVER   path to a userspace driver to exec when a dongle is found
#                    (e.g. devourer); default empty = just log
#   USBWIFI_AP       1 (default): when an AU-class Wi-Fi dongle enumerates,
#                    rejoin the saved home network (/record/usbwifi/creds.env)
#                    if present, else bring up the "AnalogAvatar-Setup"
#                    captive-portal AP (ap-up.sh). 0 = disable (logging /
#                    USBWIFI_DRIVER only).
#   USBWIFI_REJOIN   1 (default): use saved creds.env on plug-in instead of
#                    the setup AP. Falls back to the AP when the rejoin fails.

DIR=$(cd "$(dirname "$0")" && pwd)
[ -n "${PLUGIN_DATA:-}" ] && [ -r "$PLUGIN_DATA/usbwifi.env" ] && . "$PLUGIN_DATA/usbwifi.env"
[ -r /record/usbwifi/usbwifi.env ] && . /record/usbwifi/usbwifi.env

SECS=${USBWIFI_SECS:-0}
POLL_MS=${USBWIFI_POLL_MS:-1000}
DRIVER=${USBWIFI_DRIVER:-}
AP=${USBWIFI_AP:-1}
REJOIN=${USBWIFI_REJOIN:-1}

OUT=/record/usbwifi
mkdir -p "$OUT" || { echo "[usbwifi] cannot create $OUT"; exit 1; }
LOG="$OUT/usbwifi.log"

log() { echo "[$(date '+%H:%M:%S' 2>/dev/null || echo ts)] $*" | tee -a "$LOG"; }

# Known FPV / WFB / SDR dongle chips by USB VID:PID.
chip_name() {
    case "$1" in
        0bda:8812) echo "RTL8812AU (WFB monitor+inject; NO LA/SDR)";;
        0bda:881a) echo "RTL8812AU variant";;
        2357:0120) echo "TP-Link, RTL8821AU per devourer (AU-class; WFB monitor+inject; NO SDR)";;
        2357:0103|2357:010c) echo "TP-Link RTL8812AU-class (WFB; NO SDR)";;
        0bda:0820|0bda:0821|0bda:8821) echo "RTL8821AU (WFB monitor+inject; NO SDR)";;
        0bda:b812) echo "RTL8812BU (SDR LA: up to 40 MS/s USB3)";;
        2357:0115) echo "TP-Link Archer T4U v3 = RTL8812BU";;
        2357:012d) echo "TP-Link Archer T3U = RTL8812BU";;
        2357:0138) echo "TP-Link Archer T3U Plus = RTL8812BU";;
        0bda:c82c) echo "RTL8822CU (wext AP via 88x2cu.ko; WFB RX via devourer)";;
        0bda:c812) echo "RTL8812CU (SDR LA: ~2.5-5 MS/s USB2)";;
        0bda:c811) echo "RTL8811CU";;
        0bda:a81a) echo "RTL8812EU (SDR LA, 8822C code path)";;
        0bda:8813) echo "RTL8814AU";;
        0e8d:7612) echo "MT7612U";;
        *) echo "";;
    esac
}

log "=== usbwifi start ==="
log "kernel $(uname -r) machine $(uname -m)"

# A kernel panic otherwise hangs the goggles until someone power-cycles them.
# Reboot automatically after 10 s instead (the plugin then rejoins Wi-Fi).
[ -w /proc/sys/kernel/panic ] && echo 10 > /proc/sys/kernel/panic

# The framebuffer mirror does not need the dongle, but this plugin is the only
# thing guaranteed to run on every boot, so supervise it from here.
"$DIR/fbmirror-up.sh" || true
# USB role (host vs peripheral): cable-driven by the OTG adapter on the internal micro-USB.
for e in /sys/class/extcon/*; do
    [ -r "$e/name" ] || continue
    nm=$(cat "$e/name" 2>/dev/null)
    hv=$(sed -n 's/^USB_HOST=//p' "$e/state" 2>/dev/null)
    log "extcon $nm USB_HOST=${hv:-?}"
done
log "note: USB_HOST=1 means the port is in host mode; plug the dongle through a"
log "      micro-USB OTG adapter on the internal port. If it stays 0, the"
log "      adapter is not grounding the ID pin -- try a different OTG adapter."

# snapshot of currently-attached non-hub USB devices
scan_once() {
    found=""
    for d in /sys/bus/usb/devices/*; do
        [ -f "$d/idVendor" ] || continue
        vid=$(cat "$d/idVendor" 2>/dev/null)
        pid=$(cat "$d/idProduct" 2>/dev/null)
        [ "$vid" = "1d6b" ] && continue      # Linux root hub
        id="$vid:$pid"
        prod=$(cat "$d/product" 2>/dev/null)
        manu=$(cat "$d/manufacturer" 2>/dev/null)
        name=$(chip_name "$id")
        if [ -n "$name" ]; then
            log "DONGLE $id  $name  [$manu $prod]"
            found="$id"
        else
            log "usbdev $id  [$manu $prod]"
        fi
    done
    echo "$found"
}

# AU-class chips the wext kernel drivers bind (8811au.ko / 8812au.ko) -- for the
# captive-portal AP flow. BU/CU/EU are SDR parts for the devourer path.
is_au_wifi() {
    case "$1" in
        0bda:8812|0bda:881a|0bda:0820|0bda:0821|0bda:8821|\
        2357:0120|2357:0103|2357:010c|0bda:c82c|0bda:c812) return 0 ;;
    esac
    return 1
}

# kernel_bound <vid:pid> -> prints the kernel driver bound to any interface of
# that USB device (e.g. rtl8821au) and returns 0; returns 1 when unbound.
kernel_bound() {
    for d in /sys/bus/usb/devices/*; do
        [ -r "$d/idVendor" ] || continue
        [ "$(cat "$d/idVendor"):$(cat "$d/idProduct")" = "$1" ] || continue
        for i in "$d"/*:*; do
            [ -e "$i/driver" ] || continue
            n=$(basename "$(readlink "$i/driver")")
            [ "$n" = usbfs ] && continue
            echo "$n"; return 0
        done
    done
    return 1
}

# # DEFER: runs on device -- insmod/hostapd/wpa_supplicant/udhcpc happen
# # inside ap-up.sh / apply-creds.sh, never here.
# handle_dongle <vid:pid> -> 0 if the AP/rejoin flow took the dongle
handle_dongle() {
    [ "$AP" = 1 ] || return 1
    is_au_wifi "$1" || return 1
    sleep 2   # let USB enumeration settle before insmod
    if [ "$REJOIN" = 1 ] && [ -r "$OUT/creds.env" ]; then
        log "saved creds found; rejoining home network"
        if "$DIR/apply-creds.sh" "$OUT/creds.env" >>"$OUT/apply.log" 2>&1; then
            log "rejoin OK"
            return 0
        fi
        log "rejoin FAILED; falling back to setup AP"
    fi
    log "starting setup AP (ap-up.sh)"
    if "$DIR/ap-up.sh" >>"$OUT/ap.log" 2>&1; then
        log "AP flow ready -- join \"AnalogAvatar-Setup\" from a phone"
    else
        log "ap-up.sh failed (see $OUT/ap.log)"
    fi
    return 0
}

log "--- initial USB scan ---"
INIT=$(scan_once | tail -n 1)
if [ -n "$INIT" ]; then
    handle_dongle "$INIT" || true
else
    log "(no dongle yet; waiting. plug the RTL8812xU into the internal micro-USB via an OTG adapter)"
fi

start=$(cut -d. -f1 /proc/uptime 2>/dev/null || echo 0)
prev_fp=$(cat /sys/bus/usb/devices/*/idProduct 2>/dev/null | tr '\n' ',')
while :; do
    # fingerprint current device set to only log on change
    fp=$(cat /sys/bus/usb/devices/*/idProduct 2>/dev/null | tr '\n' ',')
    if [ "$fp" != "$prev_fp" ]; then
        log "--- USB device set changed ---"
        DONGLE=$(scan_once | tail -n 1)
        prev_fp="$fp"
        if [ -n "$DONGLE" ]; then
            if handle_dongle "$DONGLE"; then
                log "AP/rejoin flow owns $DONGLE; not launching USBWIFI_DRIVER"
            elif kdrv=$(kernel_bound "$DONGLE"); then
                # A libusb driver (devourer) would detach the kernel driver via
                # USBDEVFS_DISCONNECT -> forced netdev unregister under the
                # kernel driver's feet. Never steal a kernel-bound dongle.
                log "$DONGLE is bound to kernel driver '$kdrv'; not launching USBWIFI_DRIVER (rmmod it first)"
            elif [ -n "$DRIVER" ] && [ -x "$DRIVER" ]; then
                log "launching userspace driver: $DRIVER (dongle $DONGLE)"
                "$DRIVER" >>"$OUT/driver.log" 2>&1 &
            else
                log "dongle present; no userspace driver configured (USBWIFI_DRIVER unset)"
            fi
        fi
    fi
    # honour a finite watch window
    if [ "$SECS" != "0" ]; then
        now=$(cut -d. -f1 /proc/uptime 2>/dev/null || echo 0)
        [ $((now - start)) -ge "$SECS" ] && { log "watch window $SECS s elapsed"; break; }
    fi
    usleep $((POLL_MS * 1000)) 2>/dev/null || sleep 1
    # cheap every-second watchdog: restart the mirror if it ever dies
    "$DIR/fbmirror-up.sh" >/dev/null 2>&1 || true
done
log "=== usbwifi stop ==="
