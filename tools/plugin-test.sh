#!/bin/sh
# Host-side smoke test for the Walksnail-Open plugin layer.
#
#   tools/plugin-test.sh          fast checks (install/start/stop/deps/pack)
#   tools/plugin-test.sh --long   also runs the supervisor for ~18 s
#
# The tests run in a throwaway directory; nothing on the device or in the
# repository is modified.

set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SRC=$ROOT/plugin-layer/overlay/plugins
TMP=$(mktemp -d /tmp/walksnail-open-plugins.XXXXXX) || exit 1
LONG=0
[ "${1:-}" = "--long" ] && LONG=1

cleanup() {
    if [ -d "$TMP" ]; then
        sh "$TMP/plugins/pluginctl" stop depchild >/dev/null 2>&1
        sh "$TMP/plugins/pluginctl" stop lowdelayctl >/dev/null 2>&1
        pkill -f "$TMP/plugins/examples/lowdelayctl/ctl.sh" 2>/dev/null
        rm -rf "$TMP"
    fi
}
trap cleanup EXIT HUP INT TERM

fail() { echo "FAIL: $*" >&2; exit 1; }
ok()   { echo "ok: $*"; }

cp -a "$SRC" "$TMP/plugins" || fail "copy plugin layer"
cd "$TMP" || fail "cd temp"
ctl() { sh plugins/pluginctl "$@"; }

ctl doctor >/dev/null || fail "doctor"
ok "doctor"

for d in plugins/examples/*; do
    ctl validate "$d" >/dev/null || fail "validate $d"
done
ok "validate examples"

ctl pack plugins/examples/lowdelayctl "$TMP/lowdelayctl.tar.gz" >/dev/null \
    || fail "pack lowdelayctl"
[ -s "$TMP/lowdelayctl.tar.gz" ] || fail "pack produced no archive"
ok "pack archive"

ctl install plugins/examples/hello --enable >/dev/null || fail "install hello"
ctl start hello >/dev/null || fail "start hello"
sleep 2
ctl status hello | grep -q 'state:       running' || fail "hello not running"
ctl logs hello 5 | grep -q 'tick' || fail "hello produced no log output"
ctl stop hello >/dev/null || fail "stop hello"
ok "hello lifecycle"

ctl install plugins/examples/pipeline-info --enable >/dev/null || fail "install pipeline-info"
ctl start pipeline-info >/dev/null || fail "start pipeline-info"
sleep 2
ctl logs pipeline-info 80 | grep -q 'end pipeline-info' || fail "pipeline-info did not finish"
ctl stop pipeline-info >/dev/null 2>&1
ok "pipeline-info dump"

ctl install plugins/examples/syswatch --enable >/dev/null || fail "install syswatch"
PLUGIN_INTERVAL=1 ctl start syswatch >/dev/null || fail "start syswatch"
sleep 2
ctl logs syswatch 10 | grep -q 'up=' || fail "syswatch produced no snapshot"
ctl stop syswatch >/dev/null || fail "stop syswatch"
ok "syswatch"

mkdir -p "$TMP/record"
ctl install plugins/examples/recordwatch --enable >/dev/null || fail "install recordwatch"
PLUGIN_SD="$TMP/record" PLUGIN_INTERVAL=1 ctl start recordwatch >/dev/null \
    || fail "start recordwatch"
sleep 1
: > "$TMP/record/walksnail-open-test.mp4"
sleep 2
ctl logs recordwatch 20 | grep -q 'new .*walksnail-open-test.mp4' \
    || fail "recordwatch did not see the new file"
ctl stop recordwatch >/dev/null || fail "stop recordwatch"
ok "recordwatch"

# SD loose-script loader: opt-in, runs once per content hash.
mkdir -p "$TMP/sd/scripts"
cat > "$TMP/sd/scripts/mod.sh" <<EOF
#!/bin/sh
echo ran >> "$TMP/sd-script-ran"
EOF
# without the ENABLE marker, nothing runs
SD_PLUGIN_DIR="$TMP/sd" SD_SCRIPT_DIR="$TMP/sd/scripts" ctl scan-sd >/dev/null \
    || fail "scan-sd (gated)"
[ ! -f "$TMP/sd-script-ran" ] || fail "sd script ran without ENABLE marker"
# with the marker, it runs exactly once even across repeated scans
: > "$TMP/sd/scripts/ENABLE"
SD_PLUGIN_DIR="$TMP/sd" SD_SCRIPT_DIR="$TMP/sd/scripts" ctl scan-sd >/dev/null \
    || fail "scan-sd (enabled)"
SD_PLUGIN_DIR="$TMP/sd" SD_SCRIPT_DIR="$TMP/sd/scripts" ctl scan-sd >/dev/null \
    || fail "scan-sd (rescan)"
[ -f "$TMP/sd-script-ran" ] || fail "sd script did not run with ENABLE marker"
[ "$(wc -l < "$TMP/sd-script-ran")" -eq 1 ] || fail "sd script ran more than once"
ok "sd script loader"

ctl install plugins/examples/bootreport --enable >/dev/null || fail "install bootreport"
ctl start bootreport >/dev/null || fail "start bootreport"
sleep 2
ctl logs bootreport 120 | grep -q 'end report' || fail "bootreport did not finish"
ctl stop bootreport >/dev/null 2>&1
ok "bootreport"

# dependency gate: depchild must stay waiting while lowdelayctl is stopped
mkdir -p plugins/depchild
cat > plugins/depchild/plugin.conf <<'EOF'
id=depchild
name=Dep Child
version=0.1.0
api=1
depends=lowdelayctl
order=80
restart=0
EOF
printf '#!/bin/sh\necho "depchild ran"\n' > plugins/depchild/start.sh
chmod +x plugins/depchild/start.sh
ctl enable depchild >/dev/null || fail "enable depchild"
ctl start depchild >/dev/null 2>&1
[ "$(ctl status depchild | sed -n 's/^state:       //p')" = waiting ] \
    || fail "dependency gate did not hold"
ok "dependency gate"

if [ "$LONG" = 1 ]; then
    echo "running supervisor for 18 s (dependency + wait_for path)..."
    ctl install plugins/examples/lowdelayctl --enable >/dev/null || fail "install lowdelayctl"
    timeout 18 sh plugins/supervisor.sh >/dev/null 2>&1
    grep -q 'waiting for dependency lowdelayctl' log/plugins/supervisor.log \
        || fail "supervisor did not report dependency wait"
    grep -q 'started depchild' log/plugins/supervisor.log \
        || fail "supervisor did not start depchild after lowdelayctl"
    ok "supervisor ordering"
fi

echo "PASS ($TMP)"
