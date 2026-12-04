# Mod menu install kit (SD card)

The goggles' stock 39.44.18 `userapp` does not contain the OpenSnail plugin
layer, so this kit installs it together with the mod menu.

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
3. starts the supervisor, which starts `modmenu` (`keymon`).

No reboot is needed. Hold **BACK** for **10 seconds** to open the on-screen
menu, or open the web mod menu over USB:

```
http://192.168.3.100:8080/
```

The installer also installs/enables the `webui` plugin.

## Recover a frozen UI

`modmenu` stops `GlassesUI` with `SIGSTOP` while it draws. It resumes it on
exit, and `keymon` has a watchdog. If it still ends up frozen:

```sh
kill -CONT "$(cat /tmp/modmenu.ui_pid)"
rm -f /tmp/modmenu.pid /tmp/modmenu.ui_pid
```

## Logs

- `/local/log/plugins/modmenu.log`
- `/local/log/plugins/supervisor.log`

Scripts launched from the file browser log to `/record/modmenu-<name>.log`.
