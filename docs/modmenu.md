---
layout: page
title: Mod menu
---

> Install: see [Install](install.html).

Hold **BACK** on the goggles until the long-press fires (about 1–2 seconds) to
open an on-screen menu.

It is implemented as the `modmenu` plugin: a small daemon sniffs the keypad
datagrams that `fpv_grd_service` already sends on loopback, and draws the menu
straight into the live framebuffer.

## Menu

- **Plugins** — list `/local/plugins/*`; start, stop or restart one
- **Files: /record** — browse the SD card and run `*.sh`
- **Files: /local** — browse the writable userapp partition
- **Run /record/modmenu.sh** — fixed drop-in script
- **Exit** — or press BACK

Navigation uses the glass keys: UP/DOWN move, MIDDLE selects, BACK goes back or
exits.

## How it works

`fpv_grd_service` sends every key as a 3-byte UDP datagram to `127.0.0.1:6222`
(`40 <key> <flag>`). `GlassesUI` is the stock consumer; `modmenu` passively
sniffs the same packets with `AF_PACKET`, so stock keys keep working.

The menu is composited over the running UI: the panel blends `/dev/fb0` with
alpha, so the daemon paints opaque pixels into all three framebuffer buffers at
about 20 Hz. `GlassesUI` is never stopped. It repaints its OSD over the menu
every few seconds, which shows as a brief flicker.

The three buffers are snapshotted when the menu opens and restored when it
closes.

**Stock UI and the keys.** With the `keyshim` preload active (installed, then
one reboot), the menu takes a key grab while open, so `GlassesUI` does not see
the presses: no stock menu opens underneath. The grab is tied to the daemon's
PID and lapses on its own if the daemon dies. Before the reboot, the menu falls
back to sniffing and the stock UI also reacts to the keys.

**Do not restart `GlassesUI` manually.** Its display threads can get stuck in
D-state and keep port 6222 bound, which makes the next UI lose all stock keys
until a power cycle.

## Persistent code

- `/record/modmenu-boot.sh` runs once when the plugin starts, even if the menu
  is never opened.
- `/record/modmenu.sh` is one button away in the menu.
- Scripts launched from the file browser run in the background and log to
  `/record/modmenu-<name>.log`.

## Install

If the plugin layer is already installed:

```sh
pluginctl install /record/plugins/modmenu --enable
pluginctl start modmenu
```

For a stock `userapp` (no `/local/plugins`), use the SD kit in
[`flash/modmenu-sd/`](https://github.com/Fire18Parrot/Walksnail-Open/tree/main/flash/modmenu-sd):
copy `plugins.tar.gz` and `install-modmenu.sh` to the SD root, then run:

```sh
sh /record/install-modmenu.sh
```

The script installs the layer, adds the boot hook to `/local/shell/run.sh`, and
starts the supervisor. The binary is static ARM (musl), so no toolchain is
needed on the goggles. Sources, key protocol and build notes are in the plugin
README and
[`analysis/key-input.md`](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/key-input.md).
