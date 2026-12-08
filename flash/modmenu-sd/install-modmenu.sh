#!/bin/sh
# Install the Walksnail-Open plugin layer + modmenu on the goggles.
# Run from a root shell on the device:
#
#   sh /record/install-modmenu.sh [/record/plugins.tar.gz]
#
# No reboot needed: the plugin supervisor is started immediately.

set -e
SRC=${1:-/record/plugins.tar.gz}

[ "$(id -u)" = 0 ] || { echo "run as root" >&2; exit 1; }
[ -f "$SRC" ] || { echo "missing $SRC" >&2; exit 1; }
[ -d /local ] || { echo "/local not mounted" >&2; exit 1; }

mkdir -p /local/plugins
gzip -dc "$SRC" | tar xf - -C /local
chmod 755 /local/plugins/pluginctl /local/plugins/supervisor.sh 2>/dev/null || true
chmod 755 /local/plugins/examples/*/*.sh 2>/dev/null || true

if ! grep -q 'pluginctl boot' /local/shell/run.sh 2>/dev/null; then
    cp -f /local/shell/run.sh /local/shell/run.sh.bak
    awk 'BEGIN{done=0}
         /^exit$/ { if (!done) {
             print "if [ -x /local/plugins/pluginctl ]; then /local/plugins/pluginctl boot \"$BOARD_VER\" \"$HW_VER\"; fi";
             done=1;
         } }
         { print }' /local/shell/run.sh > /local/shell/run.sh.new
    mv -f /local/shell/run.sh.new /local/shell/run.sh
    chmod 755 /local/shell/run.sh
    echo "added plugin hook to /local/shell/run.sh"
fi

# keyshim: lets modmenu/doom swallow key presses so GlassesUI ignores them
# while they are in use. Needs a reboot because fpv_grd_service is not
# restarted live; until then the menus still work, but the stock UI also
# reacts to the keys.
if [ -f /local/plugins/keyshim/patch-runsh.sh ]; then
    chmod 755 /local/plugins/keyshim/patch-runsh.sh
    if ! grep -q 'libkeyshim.so' /local/shell/run.sh 2>/dev/null; then
        cp -f /local/shell/run.sh /local/shell/run.sh.keyshim.bak
    fi
    sh /local/plugins/keyshim/patch-runsh.sh /local/shell/run.sh || \
        echo "warning: keyshim not enabled; menus work but the stock UI also sees the keys"
fi

for p in modmenu webui; do
    if [ -d "/local/plugins/examples/$p" ]; then
        /local/plugins/pluginctl install "/local/plugins/examples/$p" --enable || \
            /local/plugins/pluginctl enable "$p" || true
    fi
done

# A leftover .stopped marker from an earlier manual stop blocks autostart.
rm -f /local/plugins/.state/modmenu.stopped

/local/plugins/pluginctl boot 0 0
sleep 1
/local/plugins/pluginctl list

echo
echo "modmenu should be running. Hold BACK ~1-2 s (long-press) to open it."
echo "Reboot once so the key shim is active (stops the stock UI reacting to menu/game keys)."
echo "log: /local/log/plugins/modmenu.log"
