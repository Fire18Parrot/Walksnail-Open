---
layout: page
title: Mod menu
---

Hold **BACK** on the goggles for **10 seconds** to open an on-screen menu.

It is implemented as the `modmenu` plugin: a persistent `keymon` daemon watches
the ADC key ladder (the same one `fpv_grd_service` uses) and launches a
framebuffer menu when BACK is held.

## Menu

- **Plugins** — list `/local/plugins/*`; start, stop or restart one
- **Files: /record** — browse the SD card and run `*.sh`
- **Files: /local** — browse the writable userapp partition
- **Run /record/modmenu.sh** — fixed drop-in script
- **Exit** — or press BACK

Navigation uses the glass keys: UP/DOWN move, MIDDLE selects, BACK goes back or
exits. The menu freezes `GlassesUI` with `SIGSTOP` while it owns the
framebuffer, and resumes it on exit. A watchdog in `keymon` resumes the UI even
if the menu crashes.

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
[`flash/modmenu-sd/`](https://github.com/Fire18Parrot/OpenSnail/tree/main/flash/modmenu-sd):
copy `plugins.tar.gz` and `install-modmenu.sh` to the SD root, then run:

```sh
sh /record/install-modmenu.sh
```

The script installs the layer, adds the boot hook to `/local/shell/run.sh`, and
starts the supervisor. The binaries are static ARM (musl), so no toolchain is
needed on the goggles. Sources, key mapping and build notes are in the plugin
README and
[`analysis/key-input.md`](https://github.com/Fire18Parrot/OpenSnail/blob/main/analysis/key-input.md).
