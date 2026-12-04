#!/bin/sh
# Foreground entry point. The supervisor keeps this process alive; ctl.sh
# polls the lowdelay service and logs only when the reported state changes.
exec "$PLUGIN_DIR/ctl.sh" watch
