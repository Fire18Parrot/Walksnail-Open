# Mod menu install kit (SD card)

The goggles' stock 39.44.18 `userapp` does not contain the Walksnail-Open plugin
layer, so this kit installs it together with the mod menu.

> **Prerequisite:** you need a root shell. A stock 39.44.18 unit has an unknown
> root password and no known U-Boot token, so first flash the signed alpha
> 20.22.4 and then the official 39.44.18 OTA. See
> [`../../docs/install.md`](../../docs/install.md). This kit is the **no-flash**
> path: it only adds files under `/local/plugins`.

## Prepare the card

On the host:

```sh
tar czf work/modmenu-sd/plugins.tar.gz -C /tmp/opencode/pl plugins
cp flash/modmenu-sd/install-modmenu.sh work/modmenu-sd/
```

Or use the prebuilt files already in `work/modmenu-sd/`. Copy both to the root
of the goggles' FAT32 SD card:

```
/record/plugins.tar.gz
/record/install-modmenu.sh
```

## Install on the goggles

From a root shell (serial or SSH):

```sh
sh /record/install-modmenu.sh
```

The script:

1. extracts `plugins/` into `/local/plugins`,
2. adds the `pluginctl boot` hook to `/local/shell/run.sh` (backup as
   `run.sh.bak`) so it survives reboots,
3. starts the supervisor, which starts `modmenu`.

No reboot is needed. Hold **BACK** until the long-press fires (about 1-2 s) to open the on-screen
menu, or open the web mod menu over USB:

```
http://192.168.3.100:8080/
```

The installer also installs/enables the `webui` plugin.

## Recover a frozen UI

`modmenu` never stops `GlassesUI`; it draws over the live framebuffer and
restores the saved buffers on exit. If the picture ever looks frozen after a
menu session, press BACK once to make sure the menu is closed.

Do **not** kill or restart `GlassesUI`: its display threads can get stuck in
D-state and keep UDP port 6222 bound, which makes every later UI lose the stock
keys until a power cycle. If stock keys stop working after a manual restart,
power-cycle the goggles.

## Logs

- `/local/log/plugins/modmenu.log`
- `/local/log/plugins/supervisor.log`

Scripts launched from the file browser log to `/record/modmenu-<name>.log`.
