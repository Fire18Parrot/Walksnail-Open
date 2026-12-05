#!/bin/sh
# Run on the VTX as root after the clean-system injection.
set -x
id; uname -a; cat /proc/cmdline; cat /proc/mtd
mkdir -p /factory
printf '%s\n' 'ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAICGlMWgW+mT0E+GVnk+/sKhZFjppOSgn4X4hr5poHl1N openmoul-vtx' > /factory/authorized_keys
mkdir -p /root/.ssh
cp /factory/authorized_keys /root/.ssh/authorized_keys
chmod 700 /root/.ssh; chmod 600 /root/.ssh/authorized_keys
killall dropbear 2>/dev/null
sleep 1
[ -x /local/usr/sbin/dropbear ] && cp /local/usr/sbin/dropbear /tmp/ && chmod +x /tmp/dropbear && /tmp/dropbear
sync
ls -l /factory/authorized_keys /root/.ssh/authorized_keys
