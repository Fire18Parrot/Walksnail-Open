#!/bin/sh
# ap-up.sh -- bring up the "AnalogAvatar-Setup" captive-portal AP on the
# goggles when an RTL8812xU dongle enumerates as wlan0.
#
#   ap-up.sh          (idempotent) load driver if needed, start AP + DHCP +
#                     DNS catch-all + portal web server
#   ap-up.sh stop     stop everything ap-up started (pidfile-based)
#   ap-up.sh status   print what is running
#
# # DEFER: runs on device -- every line below targets the goggles (kernel
# # 4.9.38, busybox ash). Nothing here was executed on the laptop.
#
# Services started (all static ARM binaries from work/dongle/out, deployed
# next to this script in bin/ or to /record/usbwifi/bin):
#   hostapd      AP mode via the rtl871xdrv ioctl backend (0x89F2)
#   dnsmasq      DHCP server + DNS catch-all (every name -> portal IP)
#   portal       ~400-line static HTTP server (portal.c): GET / = portal.html,
#                POST /apply = write creds.env + fork apply-creds.sh
#
# Layout on device:
#   /record/usbwifi/status.txt   phase file the portal serves at /status
#   /record/usbwifi/ap.log       this script's log
#   /tmp/usbwifi/*.pid           pid files (tmpfs; sockets would not survive
#                                the SD card's FAT filesystem anyway)
#
# Env overrides (also settable in /record/usbwifi/usbwifi.env):
#   USBWIFI_AP_SSID   AP name        (default AnalogAvatar-Setup)
#   USBWIFI_AP_CHAN   AP channel     (default 1)
#   USBWIFI_AP_IP     gateway IP     (default 192.168.77.1)
#   USBWIFI_IFACE     force iface    (default: first wlan* that appears)
#   USBWIFI_KO        kernel module  (default: picked by chip --
#                                     8811au.ko for RTL8821AU/8811AU ids,
#                                     8812au.ko for RTL8812AU; searched in
#                                     bin/ then /record/usbwifi/)

# DEFER: runs on device
set -u

DIR=$(cd "$(dirname "$0")" && pwd)
OUT=/record/usbwifi
RUN=/tmp/usbwifi
LOG="$OUT/ap.log"

# env file (same lookup order as start.sh)
[ -n "${PLUGIN_DATA:-}" ] && [ -r "$PLUGIN_DATA/usbwifi.env" ] && . "$PLUGIN_DATA/usbwifi.env"
[ -r /record/usbwifi/usbwifi.env ] && . /record/usbwifi/usbwifi.env

AP_SSID=${USBWIFI_AP_SSID:-AnalogAvatar-Setup}
AP_CHAN=${USBWIFI_AP_CHAN:-1}
AP_IP=${USBWIFI_AP_IP:-192.168.77.1}
AP_MASK=255.255.255.0
DHCP_LO=${USBWIFI_DHCP_LO:-192.168.77.100}
DHCP_HI=${USBWIFI_DHCP_HI:-192.168.77.200}
STATUS="$OUT/status.txt"
CREDS="$OUT/creds.env"

mkdir -p "$OUT" "$RUN" 2>/dev/null

log() { echo "[$(date '+%H:%M:%S' 2>/dev/null || echo ts)] $*" >>"$LOG"; }
status() { echo "$1" >"$STATUS" 2>/dev/null; }

# --- binary resolution: plugin bin/ first, then /record/usbwifi/bin ---------
find_bin() {
    for d in "$DIR/bin" /record/usbwifi/bin; do
        [ -x "$d/$1" ] && { echo "$d/$1"; return 0; }
    done
    # /record is FAT: depending on mount options files may not be executable.
    # Stage a copy in tmpfs and run that instead.
    if [ -f "/record/usbwifi/bin/$1" ]; then
        mkdir -p /tmp/usbwifi-bin
        cp "/record/usbwifi/bin/$1" "/tmp/usbwifi-bin/$1" && chmod 755 "/tmp/usbwifi-bin/$1" \
            && { echo "/tmp/usbwifi-bin/$1"; return 0; }
    fi
    return 1
}

find_ko() {
    if [ -n "${USBWIFI_KO:-}" ]; then
        [ -r "$USBWIFI_KO" ] && { echo "$USBWIFI_KO"; return 0; }
        log "USBWIFI_KO=$USBWIFI_KO not readable"
    fi
    # RTL8821AU/8811AU-class ids (aliases of 8811au.ko, morrownr 8821au tree)
    # need 8811au.ko; the 8812au tree only drives RTL8812A.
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
    out=""
    for m in $mods; do
        for p in "$DIR/$m.ko" "/record/usbwifi/$m.ko" "/record/usbwifi/mods/$m.ko"; do
            [ -r "$p" ] && { out="$out $p"; break; }
        done
    done
    [ -n "$out" ] && { echo "$out"; return 0; }
    return 1
}

alive() {  # alive <name> -- pidfile from a previous run still running?
    [ -f "$RUN/$1.pid" ] && kill -0 "$(cat "$RUN/$1.pid" 2>/dev/null)" 2>/dev/null
}

stop_one() {  # stop_one <name> [extra-process-names...]
    for n in "$@"; do
        if [ -f "$RUN/$n.pid" ]; then
            kill "$(cat "$RUN/$n.pid" 2>/dev/null)" 2>/dev/null
            rm -f "$RUN/$n.pid"
        fi
    done
    # belt-and-braces: busybox killall for anything we forgot to track
    for n in "$@"; do
        pidof "$n" >/dev/null 2>&1 && killall "$n" >/dev/null 2>&1
    done
}

stop_all() {
    log "stopping portal/dnsmasq/hostapd (+ any STA-side wpa_supplicant/udhcpc)"
    # wpa_supplicant/udhcpc included: a failed rejoin leaves them holding
    # wlan0, which would block hostapd from bringing the AP back up.
    stop_one portal dnsmasq hostapd wpa_supplicant udhcpc
    status "stopped"
}

# wait_iface: block until a wlan* interface exists (or $USBWIFI_IFACE is set).
# Prints the interface name. The vendor 8188fu path cannot load on this
# kernel (no cfg80211/mac80211 in /local/mod), so wlan0 is expected to be
# ours; we still accept the first wlan* to appear.
wait_iface() {
    [ -n "${USBWIFI_IFACE:-}" ] && { echo "$USBWIFI_IFACE"; return 0; }
    i=0
    while [ $i -lt 20 ]; do          # up to 20 s
        for n in /sys/class/net/wlan*; do
            [ -e "$n" ] || continue
            basename "$n"
            return 0
        done
        sleep 1
        i=$((i + 1))
    done
    return 1
}

up() {
    # idempotency: if the portal is already listening, do nothing
    if alive portal; then
        log "already up (portal pid $(cat "$RUN/portal.pid"))"
        return 0
    fi
    stop_all   # clear any half-dead state from a previous run

    HOSTAPD=$(find_bin hostapd) || { log "FATAL: hostapd not found (deploy bin/)"; status "error: hostapd missing"; return 1; }
    DNSMASQ=$(find_bin dnsmasq) || { log "FATAL: dnsmasq not found"; status "error: dnsmasq missing"; return 1; }
    PORTAL=$(find_bin portal)   || { log "FATAL: portal not found"; status "error: portal missing"; return 1; }

    # --- load the driver if the interface is not there yet ------------------
    IFACE=""
    for n in /sys/class/net/wlan*; do
        [ -e "$n" ] || continue
        IFACE=$(basename "$n"); break
    done
    if [ -z "$IFACE" ]; then
        KOS=$(find_ko) || { log "FATAL: no wlan* and no driver .ko found"; status "error: driver missing"; return 1; }
        log "insmod $KOS"
        # DEFER: runs on device -- kernel module load (cfg80211 first where needed)
        if ! for KO in $KOS; do insmod "$KO" >>"$LOG" 2>&1 || exit 1; done; then
            log "FATAL: insmod failed (see $LOG); dmesg tail:"
            dmesg 2>/dev/null | tail -5 >>"$LOG"
            status "error: insmod failed"
            return 1
        fi
        IFACE=$(wait_iface) || { log "FATAL: no wlan* appeared after insmod"; status "error: no wlan*"; return 1; }
        log "driver loaded, interface $IFACE"
    else
        log "interface $IFACE already present (driver loaded earlier)"
    fi

    # --- AP-side L3 ----------------------------------------------------------
    # DEFER: runs on device
    ifconfig "$IFACE" down 2>/dev/null
    ifconfig "$IFACE" "$AP_IP" netmask "$AP_MASK" up || {
        log "FATAL: cannot configure $IFACE"; status "error: ifconfig failed"; return 1; }
    log "$IFACE = $AP_IP/$AP_MASK"

    # --- hostapd (AP "AnalogAvatar-Setup", open; driver=rtl871xdrv) ---------
    HPD_CONF="$RUN/hostapd.conf"
    cat >"$HPD_CONF" <<EOF
# generated by ap-up.sh -- setup AP, local-only, no upstream
interface=$IFACE
driver=rtl871xdrv
ssid=$AP_SSID
channel=$AP_CHAN
hw_mode=g
# open network on purpose: the portal is the gate, and phones must be able
# to associate before they have credentials. Local-only, short-lived.
auth_algs=1
ignore_broadcast_ssid=0
wme_enabled=1
EOF
    # hostapd -B double-forks into the background and writes the *daemon*
    # pid to -P; the foreground process exits, so $! is useless here.
    # DEFER: runs on device
    rm -f "$RUN/hostapd.pid"
    "$HOSTAPD" -B -P "$RUN/hostapd.pid" "$HPD_CONF" >>"$LOG" 2>&1
    sleep 2
    if ! pidof hostapd >/dev/null 2>&1; then
        log "FATAL: hostapd died (see $LOG)"; dmesg 2>/dev/null | tail -5 >>"$LOG"
        status "error: hostapd failed"; stop_all; return 1
    fi
    log "hostapd up: ssid=$AP_SSID chan=$AP_CHAN driver=rtl871xdrv"

    # --- dnsmasq: DHCP + DNS catch-all --------------------------------------
    # dnsmasq daemonizes by default (fork+setsid+fork, pidfile written after
    # the final fork), so again no $! -- --pid-file is authoritative.
    # --user=root: the device's /etc/passwd has only root; dnsmasq's default
    # "nobody" would not resolve. Local-only setup AP, acceptable here.
    # DEFER: runs on device
    rm -f "$RUN/dnsmasq.pid"
    "$DNSMASQ" \
        --interface="$IFACE" --bind-interfaces \
        --dhcp-range="$DHCP_LO,$DHCP_HI,$AP_MASK,12h" \
        --address=/#/"$AP_IP" \
        --no-resolv --no-poll \
        --dhcp-leasefile="$RUN/dnsmasq.leases" \
        --pid-file="$RUN/dnsmasq.pid" \
        --user=root --group=root \
        >>"$LOG" 2>&1
    sleep 1
    if ! pidof dnsmasq >/dev/null 2>&1; then
        log "FATAL: dnsmasq died (see $LOG)"
        status "error: dnsmasq failed"; stop_all; return 1
    fi
    log "dnsmasq up: dhcp $DHCP_LO-$DHCP_HI, dns catch-all -> $AP_IP"

    # --- portal web server ---------------------------------------------------
    # GET  /        -> portal.html (and catch-all for captive-portal probes)
    # GET  /status  -> status.txt
    # POST /apply   -> creds.env + fork apply-creds.sh
    # portal does NOT fork, so $! is its real pid. It stays in the plugin's
    # process group on purpose: stopping the plugin should stop the portal.
    # DEFER: runs on device
    "$PORTAL" -p 80 -d "$DIR" -a "$DIR/apply-creds.sh" \
        -c "$CREDS" -s "$STATUS" >>"$LOG" 2>&1 &
    echo $! >"$RUN/portal.pid"
    sleep 1
    if ! pidof portal >/dev/null 2>&1; then
        log "FATAL: portal died (see $LOG)"
        status "error: portal failed"; stop_all; return 1
    fi
    log "portal up on http://$AP_IP/ (ssid entry page)"

    status "ap-up: connect to Wi-Fi \"$AP_SSID\" and enter your home credentials"
    log "AP flow ready"
    return 0
}

case "${1:-up}" in
    up)     up ;;
    stop)   stop_all ;;
    status)
        for n in hostapd dnsmasq portal; do
            if alive "$n"; then echo "$n: running (pid $(cat "$RUN/$n.pid"))"
            else echo "$n: not running"; fi
        done
        [ -r "$STATUS" ] && { echo "---"; cat "$STATUS"; }
        ;;
    *) echo "usage: $0 [up|stop|status]" >&2; exit 2 ;;
esac