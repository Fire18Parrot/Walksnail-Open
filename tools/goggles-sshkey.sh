#!/bin/sh
# Runs ON the goggles; goggles-usb-root.py uploads it to /tmp/wsroot and starts it.
#   enroll   trust the key in /tmp/wsroot/key until the next power-off (RAM only)
#   persist  also keep it on /local and restore it at each boot (one line in run.sh)
#   remove   take that line and the key out again
# No flash partition is written, only files on /local. R is a path prefix for tests.
R=${WSROOT_PREFIX:-}
T=$R/tmp/wsroot
K=$R/local/.sshkey
RUN=$R/local/shell/run.sh
HOOK='[ -x /local/.sshkey/boot.sh ] && /local/.sshkey/boot.sh # WSOPEN-SSHKEY'
MARK='# WSOPEN-SSHKEY$'
die() { echo "ABORT: $*"; rm -f "$RUN.wsnew"; exit 1; }

add_key() { # add_key FILE: append the key unless it is there
    [ -f "$1" ] || : > "$1" || return 1
    grep -Fqx -f "$T/key" "$1" || cat "$T/key" >> "$1" || return 1
    chmod 600 "$1"
}
swap_run() { # put the checked run.sh.wsnew in place
    sh -n "$RUN.wsnew" || die "new run.sh has a syntax error; the old one was kept"
    sync
    mv -f "$RUN.wsnew" "$RUN" || die "could not replace run.sh"
    sync
}
have_key() { [ "$(wc -l < "$T/key")" -eq 1 ] && grep -q '^ssh-rsa AAAA' "$T/key" || die "no valid key in $T/key"; }
enroll() {
    have_key
    # dropbear refuses keys while /root is writable by the group, as it is on stock
    mkdir -p "$R/root/.ssh" && chmod 700 "$R/root" "$R/root/.ssh" || die "/root/.ssh"
    add_key "$R/root/.ssh/authorized_keys" || die "authorized_keys"
    echo "key trusted until power-off"
}
persist() {
    [ -f "$RUN" ] || die "no $RUN"
    grep -q '# SSHKEY begin' "$RUN" && die "run.sh already has the older SSHKEY hook; nothing to do"
    n=$(grep -c "$MARK" "$RUN")
    [ "$n" -le 1 ] || die "run.sh has $n hooks"
    [ "$n" -eq 1 ] || grep -q '^exit$' "$RUN" || die "unknown run.sh: no 'exit' line to hook"
    free=$(df -k "$R/local" | tail -n 1 | awk '{print $4}')
    [ "$free" -ge 200 ] || die "only $free KB free on /local"
    enroll
    mkdir -p "$K" && chmod 700 "$K" || die "mkdir $K"
    add_key "$K/authorized_keys" || die "saving the key"
    cat > "$K/boot.sh" <<'BOOT' || die "boot.sh"
#!/bin/sh
# Walksnail-Open: /root is a RAM disk, so trust the saved SSH keys again at each boot.
mkdir -p /root/.ssh
cat /local/.sshkey/authorized_keys >> /root/.ssh/authorized_keys
chmod 700 /root /root/.ssh
chmod 600 /root/.ssh/authorized_keys
BOOT
    chmod 755 "$K/boot.sh" && sh -n "$K/boot.sh" || die "boot.sh"
    if [ "$n" -eq 0 ]; then
        cp -p "$RUN" "$K/run.sh.orig" && cmp -s "$RUN" "$K/run.sh.orig" || die "backup failed"
        cp -p "$RUN" "$RUN.wsnew" || die "copy failed"
        awk -v h="$HOOK" '!d && /^exit$/ { print h; d = 1 } { print }' "$RUN" > "$RUN.wsnew" || die "edit failed"
        [ "$(grep -c "$MARK" "$RUN.wsnew")" -eq 1 ] || die "hook not found after the edit"
        grep -v "$MARK" "$RUN.wsnew" | cmp -s - "$RUN" || die "the edit changed more than one line"
        swap_run
    fi
    echo "key kept across power-off"
}
remove() {
    [ -f "$RUN" ] || die "no $RUN"
    if grep -q "$MARK" "$RUN"; then
        cp -p "$RUN" "$RUN.wsnew" && grep -v "$MARK" "$RUN" > "$RUN.wsnew" || die "edit failed"
        [ "$(wc -l < "$RUN.wsnew")" -eq $(($(wc -l < "$RUN") - 1)) ] || die "unexpected line count"
        swap_run
        rm -rf "$K"
        sync
        echo "removed; the key stops working at the next power-off"
    else
        echo "nothing to remove"
    fi
}
case "$1" in
    enroll|persist|remove) "$1" ;;
    *) die "usage: $0 enroll|persist|remove" ;;
esac
