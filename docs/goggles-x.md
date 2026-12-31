---
layout: page
title: Goggles X
---

The plugin layer and an on-screen menu also run on the **Avatar HD Goggles X**
(firmware 39.44.18, rooted over USB as described in the
[Goggles X notes](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/goggles-x.md)).
Nothing is flashed: one line of `/local/shell/run.sh` changes and the rest lives
in `/local/gxos` (~140 KB).

To root a stock X over USB, use
[`tools/goggles-usb-root.py`](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/tools/goggles-usb-root.py)
(`check`, `enroll`, then `persist`); the steps are the same as for the
[V1](install.html#experimental-root-over-usb-without-soldering).

## Install

Build the kit on a PC with [zig](https://ziglang.org) 0.13 or newer
(`ZIG=/path/to/zig plugin-layer/goggles-x/build.sh`, output
`plugin-layer/goggles-x/dist/gxos-x.tar.gz`; no vendor files needed). Then
join the goggles' Wi-Fi and run:

```sh
cat gxos-x.tar.gz | ssh root@192.168.42.1 'cat > /tmp/gxos-x.tar.gz'
ssh root@192.168.42.1 'cd /tmp && gzip -dc gxos-x.tar.gz | tar xf - && sh gxos-x/install.sh'
```

Then reboot the goggles. The installer checks the kit, self-tests the keyshim
on the goggles and verifies the `run.sh` edit before keeping it.
`sh gxos-x/uninstall.sh` puts everything back.

## Use

About 45 seconds after boot, **hold UP** to open the menu (hold UP again, or
BACK on the main page, to close). UP/DOWN move, MIDDLE selects, BACK goes back.
While the menu is open the stock UI does not see the keys.

- **Plugins** — start, stop or restart installed plugins
- **Files /local**, **Files SD card** — browse (scripts under `/local/shell`,
  `/etc` and `/usrdata/shell` are never run)
- **System** — firmware, uptime, free space

Style and gesture: `/local/gxos/menu.conf` (`GXMENU_STYLE=teal|dark|hud`,
`GXMENU_TRIGGER=up-long|down-long|middle-long|record|back-long`).

> **Do not long-press UP on a Goggles X without the menu running.** It opens a
> hidden factory calibration page for the IR proximity sensor, and pressing
> MIDDLE there overwrites `/factory/fact_calib.json`.

Details: [`plugin-layer/goggles-x/README.md`](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/plugin-layer/goggles-x/README.md).
