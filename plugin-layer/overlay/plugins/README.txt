Walksnail-Open plugin layer
======================

This directory is the plugin/sideload layer for the Avatar HD Goggles V1
(Walksnail Avatar HD Goggles V1 / Fat Shark Dominator HD, Artosyn AR9201).

Design rule: the verified boot chain (ROM -> SPL -> U-Boot -> kernel) is not
modified.  The layer lives entirely on the writable JFFS2 `userapp` partition,
mounted at /local.  The stock `run.sh` starts it at the end of the normal boot
path.

Layout
------

  /local/plugins/
    pluginctl              control CLI
    supervisor.sh          boot supervisor / restart loop
    lib.sh                 shared shell library
    examples/hello/        minimal example plugin (disabled)
    examples/lowdelayctl/  stream-state watcher + start/stop control
    examples/pipeline-info/ one-shot video pipeline dump
    examples/syswatch/     periodic health/thermal/storage snapshot
    examples/recordwatch/  new DVR media + low-space watcher
    examples/bootreport/   one-shot system report for support
    examples/modmenu/      hold BACK -> on-screen plugin/file/script menu
    examples/webui/        browser UI over USB: plugins, files, run .sh
    <id>/plugin.conf       installed plugin manifest
    <id>/start.sh          foreground entry point
    <id>/stop.sh           optional graceful stop hook
    .state/                enable/disable/restart bookkeeping
    .data/<id>/            persistent per-plugin data
    .cache/                install staging
  /local/log/plugins/      per-plugin logs and supervisor.log
  /local/run/plugins/      pid/status files and per-plugin runtime dirs

Quick start on the device
-------------------------

  pluginctl doctor
  pluginctl list
  pluginctl enable hello
  pluginctl start hello
  pluginctl logs hello 20
  pluginctl stop hello

Stream diagnostics
------------------

  pluginctl install /local/plugins/examples/pipeline-info --enable
  pluginctl start pipeline-info
  pluginctl logs pipeline-info 80

  pluginctl install /local/plugins/examples/lowdelayctl --enable
  pluginctl start lowdelayctl
  pluginctl logs lowdelayctl 20
  DBUS_SESSION_BUS_ADDRESS=unix:path=/tmp/dbus-artosyn \
      /local/plugins/lowdelayctl/ctl.sh status

The lowdelay service is owned by fpv_ldy. `ctl.sh start`/`stop` can interrupt
the live video pipeline; `watch` is read-only.

Writing and validating a plugin
-------------------------------

  pluginctl validate ./myplugin
  pluginctl pack ./myplugin
  pluginctl install ./myplugin.tar.gz --enable
  pluginctl run myplugin          # foreground, real environment

The full manifest/environment/CLI contract is in docs/plugin-api.md in the
Walksnail-Open source tree. The supervisor honours `depends`, `order`, `wait_for`,
`restart`, `max_restarts` and `restart_delay`.

Sideload from an SD card
------------------------

Create /record/plugins/ and copy plugin archives there:

  /record/plugins/myplugin.tar.gz

The archive must contain `plugin.conf` at its root or inside one top-level
directory.  At boot (and every 60 seconds) the supervisor installs new
archives.  A plugin with `autostart=1` is enabled automatically unless it was
explicitly disabled.  Archives already installed (same sha256) are skipped.

Run loose scripts from an SD card
---------------------------------

Besides packaged plugins, the scanner can run plain scripts dropped on the
card, as root, once each:

  /record/plugins/scripts/ENABLE      <- required opt-in marker (any content)
  /record/plugins/scripts/mything.sh

Each `*.sh` in /record/plugins/scripts/ runs once per content (sha256), at
boot and on `pluginctl scan-sd`; edit the file (new hash) to make it run
again.  This is OFF unless the `ENABLE` marker is present (or the environment
sets `PLUGIN_SD_SCRIPTS=1`), so inserting a foreign card does not execute
anyone's code as root.  Scripts get the same PLUGIN_* environment a plugin
gets (PLUGIN_SD, PLUGIN_BOARD_VER, ...); output goes to
log/plugins/sdscript.<name>.log.

Sideload over USB networking
----------------------------

The stock firmware exposes an RNDIS gadget and starts dropbear when present.
Addresses from `start_rndis_ip.sh`:

  SRC board, device mode:  192.168.3.100
  SINK board, device mode: 172.16.3.100
  SINK board, host mode:   192.168.42.100

Then:

  scp myplugin.tar.gz root@192.168.3.100:/record/plugins/
  ssh root@192.168.3.100 pluginctl scan-sd

If /record is not mounted, copy to /tmp and install directly:

  scp myplugin.tar.gz root@192.168.3.100:/tmp/
  ssh root@192.168.3.100 'pluginctl install /tmp/myplugin.tar.gz --enable'

Writing a plugin
----------------

Minimum:

  myplugin/
    plugin.conf
    start.sh

`start.sh` runs in the foreground.  Use `exec` for a daemon, or keep the
process in the foreground.  stdout/stderr are appended to the plugin log.
See docs/plugin-api.md for the manifest keys and environment.

Minimal manifest:

  id=myplugin
  name=My Plugin
  version=0.1.0
  api=1
  autostart=0
  restart=1
  wait_for=/dev/ar_lancher
  wait_timeout=10

Security
--------

Plugins are trusted native code running as root.  There is no signature
verification in this layer.  Only install code you trust, and treat SD cards
and the RNDIS/SSH link as privileged access.  The stock secure-boot chain is
untouched, so a bad plugin can break the running system but cannot change the
verified boot path by itself.

Space
-----

`userapp` is 13 MiB and JFFS2-compressed.  The stock tree already uses most of
it.  Keep plugin code small; put large assets in /record (SD) or in
/local/plugins/.data/<id> only when they fit.  `pluginctl doctor` prints free
space.
