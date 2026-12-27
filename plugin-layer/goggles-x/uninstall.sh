#!/bin/sh
# Walksnail-Open :: Goggles X port — uninstaller. Runs ON the goggles, as root:
#
#   sh gxos-x/uninstall.sh
#
# Stops the menu and the plugins, puts the stock fpv_grd_service line back in
# /local/shell/run.sh and deletes /local/gxos. The keyshim stays loaded in the running
# fpv_grd_service until the next boot (harmless: without the menu nobody grabs keys).
set -u
D=/local/gxos
RUNSH=/local/shell/run.sh
HOOK_RE='^( /local/gxos/grd.sh \$BOARD_VER || fpv_grd_service \$BOARD_VER ) &[[:space:]]*$'
STOCK='fpv_grd_service $BOARD_VER \&'
die() { echo "ABORT: $*" >&2; exit 1; }
[ "$(id -u)" = 0 ] || die "run as root"

rm -f "$D/menu.enabled" "$D/runtime.enabled" "$D/keyshim.enabled"
P=$(cat /tmp/gxos-rt/run/supervisor.pid 2>/dev/null); [ -n "$P" ] && kill "$P" 2>/dev/null
[ -x "$D/pluginctl" ] && for id in $("$D/pluginctl" list 2>/dev/null | awk 'NR>1 {print $1}'); do
    "$D/pluginctl" stop "$id" >/dev/null 2>&1
done
for p in $(ps | grep '[g]xos/menu.sh' | awk '{print $1}'); do kill "$p" 2>/dev/null; done
P=$(pidof gxmenu); [ -n "$P" ] && kill $P
rm -f /tmp/keygrab /tmp/keyreserve

n=$(grep -c "$HOOK_RE" "$RUNSH")
if [ "$n" = 1 ]; then
    cp -p "$RUNSH" /tmp/run.sh.before
    sed -i "s#$HOOK_RE#$STOCK#" "$RUNSH"
    if [ "$(grep -c 'gxos/grd.sh' "$RUNSH")" != 0 ] || [ "$(wc -l < "$RUNSH")" != "$(wc -l < /tmp/run.sh.before)" ] || ! sh -n "$RUNSH"; then
        cp -p /tmp/run.sh.before "$RUNSH"; die "run.sh restore failed; left as it was"
    fi
    echo ">> run.sh: stock line restored"
    grep -n '^fpv_grd_service' "$RUNSH"
else
    echo ">> run.sh: no goggles-os hook found ($n); unchanged"
fi
rm -rf "$D" /tmp/gxos-rt
sync
echo "Uninstalled. Reboot to unload the keyshim. (Backup kept: /local/shell/run.sh.gxos.bak)"
