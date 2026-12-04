#!/bin/sh
# Always-on daemon: sniffs the goggles' key packets, opens the on-screen menu
# on a BACK long-press, and draws over the live UI (which keeps running).
#
# Optional persistent hook: /record/modmenu-boot.sh runs once at plugin start,
# even if the menu is never opened.

if [ -x /record/modmenu-boot.sh ]; then
    /record/modmenu-boot.sh </dev/null >>/record/modmenu-boot.log 2>&1 &
fi

exec "$PLUGIN_DIR/bin/modmenu"
