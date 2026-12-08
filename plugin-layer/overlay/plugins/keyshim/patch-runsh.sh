#!/bin/sh
# Make fpv_grd_service start with the keyshim preload. Idempotent.
#
#   patch-runsh.sh /local/shell/run.sh
#
# Only the fpv_grd_service line gets LD_PRELOAD (not the whole script), so no
# other process is affected. If the library is missing, ld.so just prints a
# warning and the service runs normally.
set -eu
RUNSH=${1:-/local/shell/run.sh}
LIB=/local/plugins/keyshim/lib/libkeyshim.so

[ -f "$RUNSH" ] || { echo "keyshim: $RUNSH not found" >&2; exit 1; }
if grep -q 'libkeyshim.so' "$RUNSH"; then
    echo "keyshim: run.sh already patched"
    exit 0
fi
grep -q '^fpv_grd_service \$BOARD_VER &' "$RUNSH" || {
    echo "keyshim: expected 'fpv_grd_service \$BOARD_VER &' line not found" >&2
    exit 1
}
sed -i "s|^fpv_grd_service \\\$BOARD_VER &|LD_PRELOAD=$LIB fpv_grd_service \$BOARD_VER \&|" "$RUNSH"
grep -q 'libkeyshim.so' "$RUNSH" || { echo "keyshim: patch failed" >&2; exit 1; }
echo "keyshim: run.sh patched (active after the next boot)"
