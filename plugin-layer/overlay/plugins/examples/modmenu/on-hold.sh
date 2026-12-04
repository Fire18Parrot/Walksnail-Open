#!/bin/sh
# Called by keymon after BACK has been held for 10 s. The menu takes a lock,
# so a second invocation exits immediately.
exec "$PLUGIN_DIR/bin/modmenu"
