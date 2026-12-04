#!/bin/sh
# Persistent key daemon. The supervisor tracks this process; modmenu is
# spawned only when BACK is held for 10 s.
#
# Optional persistent hook: /record/modmenu-boot.sh runs once at plugin start,
# even if the on-screen menu is never opened.

if [ -x /record/modmenu-boot.sh ]; then
    /record/modmenu-boot.sh </dev/null >>/record/modmenu-boot.log 2>&1 &
fi

exec "$PLUGIN_DIR/bin/keymon"
