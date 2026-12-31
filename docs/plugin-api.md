---
layout: page
title: Plugin API
---

# Walksnail-Open plugin layer — API and operations

Target: Walksnail Avatar HD Goggles V1 (Artosyn AR9201), 39.44.18 and 39.44.27.
The same runtime is used on the [Goggles X](goggles-x.html). The layer is plain POSIX shell (BusyBox ash) and lives entirely on
the writable `userapp` partition, mounted at `/local`. The verified boot chain
(ROM → SPL → U-Boot → kernel) is not modified.

This document is the contract for plugin authors and for the host-side test
harness (`tools/plugin-test.sh`).

---

## 1. Design rules

1. **No boot-chain changes.** Plugins run after the stock `run.sh` has started
   the RTOS, `fpv_ldy`, the UI and `fpv_grd_service`.
2. **Foreground process contract.** `start.sh` must either `exec` its daemon or
   stay in the foreground. The supervisor records and watches that PID.
3. **Nothing is hidden.** Logs go to `/local/log/plugins/<id>.log`; persistent
   data goes to `/local/plugins/.data/<id>/`.
4. **Plugins are trusted native code running as root.** There is no signature
   check; see §10.
5. **The layer must remain removable at runtime.** `pluginctl disable <id>`
   stops the plugin and prevents autostart; deleting `/local/plugins` returns
   the device to stock behaviour on the next boot.

---

## 2. Layout

```
/local/plugins/
  pluginctl                 control CLI (installed, executable)
  supervisor.sh             boot supervisor / restart loop
  lib.sh                    shared shell library
  examples/hello/           minimal long-running plugin
  examples/lowdelayctl/     stream-state watcher + start/stop control
  examples/pipeline-info/   one-shot diagnostic dump
  <id>/plugin.conf          installed plugin manifest
  <id>/start.sh             foreground entry point
  <id>/stop.sh              optional graceful stop hook
  .state/                   enable/disable/restart bookkeeping
  .data/<id>/               persistent per-plugin data
  .cache/                   install staging
/local/log/plugins/         per-plugin logs + supervisor.log
/local/run/plugins/         pid/status files + per-plugin runtime dirs
```

`PLUGIN_ROOT` is `/local`; `PLUGINS_DIR` is `/local/plugins`. The same tree
works when the layer is started from a custom initramfs, where `PLUGIN_ROOT`
resolves to the initramfs directory instead.

Shipped examples:

| Example | Behaviour |
|---|---|
| `hello` | minimal long-running loop; lifecycle test |
| `pipeline-info` | one-shot video/media/device/D-Bus dump |
| `lowdelayctl` | watches `com.artosyn.lowdelay`; optional stream start/stop |
| `syswatch` | periodic uptime/load/memory/storage/thermal/USB-net line |
| `recordwatch` | logs new media under `/record` and warns on low free space |
| `bootreport` | one-shot system report (kernel, mtd, mounts, modules, plugins) |
| `modmenu` | hold BACK for an on-screen plugin/file/script menu; passively sniffs the keypad UDP packets, draws over the live UI |
| `webui` | browser UI over USB: plugin control, file browser, script runner, logs |
| `iqprobe` | research tool: read-only sweep of the baseband registers; run on a V1, found no sample register |
| `doom` | Doom (doomgeneric) on the goggles' screen with the glass keys; needs your own WAD in `/record/doom/` |
| `usbwifi` | Wi-Fi through a USB adapter, plus a live screen mirror ([guide](wifi.html)) |
| `analog` | analog picture on the goggles' screen; needs the `avlive` program ([guide](analog.html)) |

---

## 3. Package layout

A plugin is a directory with at least:

```
myplugin/
  plugin.conf
  start.sh
```

`stop.sh` is optional. Extra files (`bin/`, `lib/`, `assets/`) are allowed;
`bin/` and `lib/` are added to `PATH` and `LD_LIBRARY_PATH` at runtime.

The installer accepts a directory, `.tar.gz`/`.tgz`, or `.tar`. The archive may
contain `plugin.conf` at its root or exactly one top-level directory containing
it.

---

## 4. Manifest (`plugin.conf`)

`key=value`, one per line, `#` comments. Values may be quoted. Unknown keys are
ignored (but see `pluginctl validate`).

| Key | Default | Meaning |
|---|---|---|
| `id` | directory name | Plugin id: `[A-Za-z0-9._-]`, stable, used in paths |
| `name` | `id` | Human-readable name |
| `version` | `0` | Free-form version string |
| `description` | — | One line for humans |
| `author` | — | Free-form |
| `api` | `1` | Plugin API version; must be ≤ `pluginctl version` |
| `arch` | `any` | `any`, `arm`, `armhf` |
| `order` | `50` | Start order, lower first (zero-padded sort) |
| `depends` | — | Comma/space separated plugin ids that must be running |
| `autostart` | `0` | `1` enables the plugin on install unless explicitly disabled |
| `restart` | `1` | `1` restarts after an unexpected exit |
| `max_restarts` | `0` | `0` = unlimited; otherwise maximum consecutive restarts |
| `restart_delay` | `5` | Seconds before a restart |
| `stop_timeout` | `5` | Seconds between `SIGTERM` and `SIGKILL` |
| `wait_for` | — | Colon-separated absolute paths that must exist before start |
| `wait_timeout` | `30` | Seconds to wait for `wait_for`; then start anyway |

Example:

```ini
id=lowdelayctl
name=Lowdelay Stream Control
version=0.2.0
description=Watches the lowdelay D-Bus service and logs state changes.
api=1
arch=any
order=60
autostart=0
restart=1
max_restarts=0
restart_delay=10
stop_timeout=5
wait_for=/dev/ar_lancher
wait_timeout=10
```

`depends` is enforced: a plugin whose dependency is not running stays in state
`waiting` and is retried every supervisor tick. Combined with `order`, this
gives deterministic startup.

---

## 5. Runtime environment

`start.sh` and `stop.sh` run with the plugin directory as the working
directory and these variables exported:

| Variable | Value |
|---|---|
| `PLUGIN_ID` | Plugin id |
| `PLUGIN_DIR` | `/local/plugins/<id>` |
| `PLUGIN_DATA` | `/local/plugins/.data/<id>` (created before start) |
| `PLUGIN_LOG` | `/local/log/plugins/<id>.log` |
| `PLUGIN_RUN` | `/local/run/plugins/<id>` (created before start) |
| `PLUGIN_STATE` | `/local/plugins/.state` (shared state directory) |
| `PLUGIN_ROOT` | `/local` |
| `PLUGIN_API` | `1` |
| `PLUGIN_SD` | `/record` |
| `PLUGIN_TMP` | `/tmp` |
| `PLUGIN_BOARD_VER` | Value passed to `pluginctl boot` by `run.sh` |
| `PLUGIN_HW_VER` | Value passed to `pluginctl boot` by `run.sh` |
| `DBUS_SESSION_BUS_ADDRESS` | Defaults to `unix:path=/tmp/dbus-artosyn` |

`PATH` is `<plugin>/bin:/local/usr/bin:/usr/bin:/bin:/usr/sbin:/sbin`.
`LD_LIBRARY_PATH` is `<plugin>/lib:/local/usr/lib:/usr/lib:/lib`.

Stdout and stderr are appended to `PLUGIN_LOG`. The log is rotated to `.1`
when it exceeds 1 MiB.

---

## 6. Lifecycle and states

1. `pluginctl boot <board> <hw>` is called near the end of `run.sh` (the only
   Walksnail-Open addition to the stock startup script).
2. It records `run/plugins/board.env`, scans `/record/plugins` for archives,
   and starts `supervisor.sh` detached (singleton via `flock`).
3. Every 5 s the supervisor reconciles `depends`/`order`/`wait_for`, restarts
   crashed plugins with the manifest policy, and rescans the SD card every 60 s.

States reported by `pluginctl status`:

| State | Meaning |
|---|---|
| `stopped` | Not running, no pending retry |
| `starting` | Process was just launched |
| `running` | PID is alive |
| `waiting` | Waiting for `depends` or `wait_for` |
| `backoff` | Exited; retry scheduled |
| `exited` | Exited and policy says do not restart |
| `failed` | Could not be launched |
| `stopping` | `stop.sh`/`SIGTERM` in progress |

A plugin that stays up for 60 s resets its restart budget. `max_restarts=0`
means unlimited retries.

---

## 7. CLI reference

Run as `/local/plugins/pluginctl <command>` (it is also on `PATH` via
`run.sh`).

| Command | Purpose |
|---|---|
| `list` | Table of id/state/pid/autostart/version/name |
| `status [id]` | Detailed state for one plugin, or the table |
| `info <id>` | Manifest and installed files |
| `install <dir\|tar> [--force] [--enable]` | Install or replace |
| `remove <id> [--purge]` | Uninstall; `--purge` deletes `.data/<id>` |
| `enable <id>` / `disable <id>` | Autostart control (disable also stops) |
| `start <id>` / `stop <id>` / `restart <id>` | Immediate control |
| `run <id>` | Foreground run with the plugin environment (debug) |
| `validate <dir>` | Manifest/layout check before install or pack |
| `pack <dir> [out.tar.gz]` | Build a sideload archive |
| `logs <id> [lines]` | Tail the plugin log (default 50) |
| `scan-sd` | Install new `/record/plugins/*.tar.gz` |
| `doctor` | Directories, tools, D-Bus socket, devices, free space |
| `boot [board] [hw]` | Boot entry used by `run.sh` |
| `version` | Plugin API version |

`doctor` and `validate` are the two commands to run first when something does
not start.

---

## 8. Sideload

### SD card

Create `/record/plugins/` and copy archives:

```
/record/plugins/myplugin.tar.gz
```

At boot and every 60 s the supervisor installs new archives. Archives already
installed with the same SHA-256 are skipped. A manifest with `autostart=1` is
enabled unless it was explicitly disabled.

### USB networking / SSH

The stock firmware exposes an RNDIS gadget and starts Dropbear when present
(addresses from `start_rndis_ip.sh`):

| Board mode | Address |
|---|---|
| SRC, device mode | `192.168.3.100` |
| SINK, device mode | `172.16.3.100` |
| SINK, host mode | `192.168.42.100` |

```sh
scp myplugin.tar.gz root@192.168.3.100:/record/plugins/
ssh root@192.168.3.100 pluginctl scan-sd
```

If `/record` is not mounted:

```sh
scp myplugin.tar.gz root@192.168.3.100:/tmp/
ssh root@192.168.3.100 'pluginctl install /tmp/myplugin.tar.gz --enable'
```

---

## 9. Video pipeline integration

A plugin can observe and, within limits, control the live video pipeline. The
full evidence map is in `analysis/plugin-video-api.md`; the practical surface
is:

### 9.1 Session bus

`DBUS_SESSION_BUS_ADDRESS=unix:path=/tmp/dbus-artosyn`. The stock
`dbus-daemon` is started from `rcS`/`start_fb.sh` with `dbus.conf`.

### 9.2 `com.artosyn.lowdelay` (owned by `fpv_ldy`)

- Object: `/com/artosyn/lowdelay`
- Interface: `com.artosyn.lowdelay.interface`
- Methods: `get_status()`, `start_stream()`, `stop_stream()`, `set_log_state(u)`
- Signals: `pipeline_state_changed`, `video_input_state`, `network_status`,
  `err_info`

Shell example:

```sh
gdbus call --session --dest com.artosyn.lowdelay \
  --object-path /com/artosyn/lowdelay \
  --method com.artosyn.lowdelay.interface.get_status
```

`dbus-send` is an alternative on images without `gdbus`:

```sh
dbus-send --session --print-reply --dest=com.artosyn.lowdelay \
  /com/artosyn/lowdelay com.artosyn.lowdelay.interface.get_status
```

`get_status` returns a variant containing an array of integers; the exact
field layout is not decoded. Treat it as opaque and log changes.

### 9.3 Recording and capture

The stock recorder is `libar_fpv_mp4.so` (`fpv_record_cfg/init/start/stop/
get_status/service`), muxing H.264 from `/dev/avc_encoder-0` into MP4. The
goggles' record key is handled by `fpv_grd_service`. These are C APIs; shell
plugins cannot call them without a compiled helper (see §9.6).

### 9.4 Display / overlay

- `/dev/fb0` is the Qt UI plane (1920x1080, `ar_framebuffer.ko`).
- `/dev/ar_overlay` is the overlay device opened by that module.
- `/dev/ar_display` is the panel control device (`ar_display_ctl`).
- Writing directly to `/dev/fb0` while `GlassesUI` is running causes tearing or
  is overwritten; prefer the compositor/overlay path.

### 9.5 Local command server (undocumented)

`fpv_grd_service` listens on TCP **6222** (`INADDR_ANY`, `listen(5)`) and
accepts framed command packets. The UI connects to `127.0.0.1:6222`. The same
binary contains record start/stop/trigger handlers and baseband `devmem`
commands; the framing includes header and payload checksums, so this is not a
stable public API. Do not build a plugin on it without first capturing the UI's
own traffic. See `analysis/plugin-video-api.md` §5.

### 9.6 What needs a compiled helper

The following are exported C APIs in `/local/usr/lib` and require an ARM
helper binary linked against them:

| Library | Capability |
|---|---|
| `libmultimedia.so` | pipeline open/start/stop, snapshot, resolution/FPS, encoders/decoders, GUI canvas |
| `libar_fpv_mp4.so` | MP4 recording start/stop/status |
| `libarcast_client.so` | `mcam` client: stream, recorder, `do_capture`, bitrate/FPS/resolution/zoom/audio |
| `liblowdelay_client.so` | C wrappers for the lowdelay interface |

The repository has no ARM cross-toolchain, so these helpers are not built here.
Shell plugins should stay on the D-Bus and file interfaces.

---

## 10. Security

Plugins run as **root** with no signature verification. The threat model is the
same as the stock RNDIS/SSH shell: anyone who can write to `/local`, the SD
card, or the USB network can run code. The layer does not widen the verified
boot surface — a bad plugin can break the running system but cannot change the
signed boot chain by itself.

Mitigations available today:

- install only from media you control;
- `pluginctl disable <id>` before removing an archive;
- keep `restart=0` for one-shot diagnostics so a failing plugin cannot loop;
- `pluginctl doctor` reports free space before installing.

---

## 11. Space and performance

`userapp` is a JFFS2 partition and is shared with the stock UI and libraries.
Check with:

```sh
df -k /local
pluginctl doctor
```

Plugin code should be small. Put media and logs that can grow on `/record`
(SD), not in `/local/plugins/.data`. The supervisor wakes every 5 s; keep
`start.sh` cheap and do heavy work in the background process it `exec`s.

---

## 12. Debugging checklist

1. `pluginctl doctor` — directories, tools, bus socket, device nodes, space.
2. `pluginctl validate <dir>` — manifest and layout.
3. `pluginctl run <id>` — see the real stdout/stderr in the foreground.
4. `pluginctl logs <id> 100` — check the daemon log.
5. `cat /local/log/plugins/supervisor.log` — dependency/restart decisions.
6. `pluginctl status <id>` — `waiting` means `depends`/`wait_for`, not a crash.
7. On the host: `tools/plugin-test.sh --long` runs the whole lifecycle in a
   throwaway directory.


---

## Key grab (keyshim)

Plugins that draw over the UI and want the glass keys for themselves (modmenu,
doom) take a **key grab**: write your PID to `/tmp/keygrab`. While that process
is alive, the `keyshim` preload inside `fpv_grd_service` swallows key packets so
`GlassesUI` never sees them; delete the file to release. Keys are read from the
mirror port `127.0.0.1:6223` (UDP, `40 <key> <flag> <grabbed>`). The shim is
enabled by patching `run.sh` and needs one power cycle.

A tool can also **reserve one gesture**: write `<pid> <key> <flag>` to
`/tmp/keyreserve`. While that PID is alive, that exact key and flag never reach
`GlassesUI` (they are mirrored with `grabbed=1`), and every other key passes.
The Goggles X menu uses this for its open gesture. See
[`plugin-layer/overlay/plugins/keyshim/README.md`](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/plugin-layer/overlay/plugins/keyshim/README.md).
