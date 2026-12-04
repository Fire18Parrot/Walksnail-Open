# modmenu

Hold **BACK** on the goggles for **10 seconds** to open an on-screen menu:

- **Plugins** — list `/local/plugins/*`, start / stop / restart via `pluginctl`
- **Files: /record** and **Files: /local** — browse directories, run `*.sh`
- **Run /record/modmenu.sh** — a fixed drop-in script
- **Exit** / BACK — return to the stock UI

The menu uses the same ADC key ladder as `fpv_grd_service`:

| Key | Raw ADC | Scaled | Enum |
|---|---:|---:|---:|
| record | ~227 | 400 | 6 |
| **back** | **~341** | **600** | **7** |
| up | ~455 | 800 | 0 |
| left | ~568 | 1000 | 2 |
| right | ~682 | 1200 | 3 |
| middle | ~795 | 1400 | 4 |
| down | ~909 | 1600 | 1 |
| match | ~1023 | 1800 | 5 |

`keymon` polls ADC channel 6 through `/dev/mem` (the same registers
`fpv_grd_service` uses) and launches `modmenu` after a 10 s hold. Short presses
are left to the stock UI.

## Behaviour and safety

- `modmenu` `SIGSTOP`s `GlassesUI` before taking over `/dev/fb0` and `SIGCONT`s
  it on exit. The video pipeline (`fpv_ldy`) keeps running.
- A watchdog in `keymon` resumes the UI if `modmenu` is killed without cleanup.
- The menu exits automatically after 120 s idle and restores the UI.
- The menu takes an `flock` on `/tmp/modmenu.lock`, so it cannot run twice.
- The ADC access is read-mostly but issues the same channel/config writes as
  `fpv_grd_service`; if you see key glitches, disable autostart and test
  manually.

## Persistent code

- `/record/modmenu-boot.sh` runs once when the plugin starts (even if the menu
  is never opened), with output in `/record/modmenu-boot.log`.
- `/record/modmenu.sh` is available from the menu's main page.
- Scripts launched from the file browser run in the background with output in
  `/record/modmenu-<name>.log` (or `/tmp` if `/record` is not mounted).

## Build

The binaries are static ARM (musl), built from `src/`:

```sh
cd src
make CC=/path/to/arm-linux-musleabihf-gcc
```

The included `bin/keymon` and `bin/modmenu` were built with
`arm-linux-musleabihf-gcc 11.2.1` (`-static -no-pie -O2 -s`).

Self-tests (run on the host with `qemu-arm-static`):

```sh
qemu-arm-static bin/keymon --map 341        # raw=341 scaled=600 key=7
qemu-arm-static bin/modmenu --list /record
qemu-arm-static bin/modmenu --render /tmp/modmenu.ppm
```

## Install

From the source tree, copy the plugin directory to the SD card and sideload:

```sh
cp -a plugin-layer/overlay/plugins/examples/modmenu /media/card/plugins/
# on the goggles:
pluginctl install /record/plugins/modmenu --enable
pluginctl start modmenu
```

Or install it into the `userapp` tree and rebuild the JFFS2 image. The plugin
needs `/dev/mem`, `/dev/fb0` and the stock `fpv_grd_service` running.
