#!/bin/sh
# Walksnail-Open :: Goggles X port — installer. Runs ON the goggles, as root, from the
# unpacked kit (SD card or /tmp):
#
#   sh gxos-x/install.sh
#
# Installs into /local/gxos: the keyshim, the on-screen menu (gxmenu) and the plugin
# runtime with the hello example. Changes ONE line of /local/shell/run.sh
# (fpv_grd_service -> /local/gxos/grd.sh, with a fallback to the stock line), keeping a
# copy in /local/shell/run.sh.gxos.bak. Takes effect on the next boot.
# Idempotent: running it again updates the files and leaves run.sh alone.
# Undo with uninstall.sh.
set -u
KIT=$(cd "$(dirname "$0")" && pwd)
D=/local/gxos
RUNSH=/local/shell/run.sh
BAK=/local/shell/run.sh.gxos.bak
STOCK_RE='^fpv_grd_service \$BOARD_VER &[[:space:]]*$'
NEWLINE='( /local/gxos/grd.sh $BOARD_VER || fpv_grd_service $BOARD_VER ) \&'
T=/tmp/gxos-inst

die() { echo "ABORT: $*" >&2; rm -rf "$T"; exit 1; }
say() { echo ">> $*"; }

# --- 1. checks (nothing is written before all of them pass) ---------------------------
[ "$(id -u)" = 0 ] || die "run as root"
[ -f "$RUNSH" ] || die "$RUNSH not found (is this a Walksnail goggle?)"
[ -S /tmp/qtembedded-0/QtEmbedded-0 ] && [ -f /lib/libQtGui.so.4.8.7 ] ||
    die "no Qt QWS display server (GlassesUI -qws) found: this kit is for the Goggles X"
pidof fpv_grd_service >/dev/null || die "fpv_grd_service is not running"
if grep -q 'pluginctl boot' "$RUNSH" || grep -q 'libkeyshim.so' "$RUNSH" && ! grep -q 'gxos/grd.sh' "$RUNSH"; then
    die "run.sh already has the V1 plugin/keyshim hooks (install-modmenu.sh); remove them first"
fi
hooked=$(grep -c 'gxos/grd.sh' "$RUNSH")
stock=$(grep -c "$STOCK_RE" "$RUNSH")
[ "$hooked" = 1 ] || [ "$stock" = 1 ] ||
    die "expected exactly one line 'fpv_grd_service \$BOARD_VER &' in run.sh, found $stock"

say "checking kit integrity (SHA256SUMS)"
cd "$KIT" || die "cannot enter $KIT"
while read -r sum f; do
    [ -f "$f" ] || die "kit file missing: $f"
    [ "$(sha256sum "$f" | cut -d' ' -f1)" = "$sum" ] || die "kit file corrupt: $f"
done < SHA256SUMS

free=$(df /local | tail -n 1 | awk '{print $4}')
[ "$free" -gt 300 ] || die "only ${free} KB free in /local (need ~300)"

say "keyshim self-test (test ports, nothing touched)"
rm -rf "$T"; mkdir -p "$T"
cp files/shimtest files/libkeyshim-test.so "$T/" && chmod 755 "$T/shimtest"
(cd "$T" && LD_PRELOAD="$T/libkeyshim-test.so" ./shimtest > "$T/shimtest.out" 2>&1)
rc=$?; rm -f /tmp/keygrab.test /tmp/keyreserve.test
grep -q 'RESULT: all passed' "$T/shimtest.out" && [ $rc = 0 ] || { cat "$T/shimtest.out"; die "keyshim self-test failed"; }
echo "   $(grep -c '^ok' "$T/shimtest.out") checks passed"

# --- 2. files (in-use files are replaced by rename, never overwritten in place) --------
say "installing files into $D"
mkdir -p "$D/bin" "$D/lib" "$D/runtime" || die "mkdir $D"
put() { cp "$1" "$2.new" && chmod "$3" "$2.new" && mv -f "$2.new" "$2" || die "copy $1"; }
put files/lib/libkeyshim.so "$D/lib/libkeyshim.so" 644
put files/bin/gxmenu        "$D/bin/gxmenu"        755
put files/bin/gxkey         "$D/bin/gxkey"         755
for f in grd.sh menu.sh plugins.sh pluginctl; do put "files/$f" "$D/$f" 755; done
for f in lib.sh pluginctl supervisor.sh; do put "files/runtime/$f" "$D/runtime/$f" 755; done
for f in grd.sh menu.sh plugins.sh pluginctl runtime/lib.sh runtime/pluginctl runtime/supervisor.sh; do
    sh -n "$D/$f" || die "syntax error in $D/$f"
done
[ -f "$D/menu.conf" ] || printf 'GXMENU_STYLE=teal\nGXMENU_TRIGGER=up-long\n' > "$D/menu.conf"
touch "$D/keyshim.enabled" "$D/menu.enabled" "$D/runtime.enabled"
rm -f "$D/keyshim.tries" "$D/menu.tries" "$D/runtime.tries"

say "installing the hello example plugin"
"$D/pluginctl" install "$KIT/files/examples/hello" --enable --force || die "pluginctl install hello"

# --- 3. the run.sh hook -----------------------------------------------------------------
if [ "$hooked" = 1 ]; then
    say "run.sh already hooked; left unchanged"
else
    say "hooking run.sh (copy in $BAK)"
    [ -f "$BAK" ] || cp -p "$RUNSH" "$BAK" || die "backup failed"
    cp -p "$RUNSH" "$T/run.sh.before"
    sed -i "s#$STOCK_RE#$NEWLINE#" "$RUNSH"
    c=$(grep -c 'gxos/grd.sh' "$RUNSH"); o=$(grep -c "$STOCK_RE" "$RUNSH")
    lb=$(wc -l < "$T/run.sh.before"); la=$(wc -l < "$RUNSH")
    if [ "$c" != 1 ] || [ "$o" != 0 ] || [ "$lb" != "$la" ] || ! sh -n "$RUNSH"; then
        cp -p "$T/run.sh.before" "$RUNSH"
        die "run.sh verification failed (hook=$c stock=$o lines $lb->$la); restored"
    fi
    grep -n 'gxos/grd.sh' "$RUNSH"
fi
sync
rm -rf "$T"
df /local | tail -n 1
echo
echo "Installed. REBOOT the goggles to activate it. About 45 s after boot:"
echo "  hold UP (long press) -> goggles-os menu        (keys never reach the stock UI)"
echo "  boot log: /tmp/gxos-boot.log     plugins: $D/pluginctl list"
echo "Undo: sh $KIT/uninstall.sh"
