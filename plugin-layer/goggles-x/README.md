# Goggles X port

Brings the Walksnail-Open plugin layer and an on-screen menu to the **Avatar HD
Goggles X** (AR9201, firmware 39.44.18, rooted with the HID `ucmd` chain in
[`analysis/goggles-x.md`](../../analysis/goggles-x.md)). Tested on a real unit.

| Part | What it is |
|---|---|
| `../overlay/plugins/keyshim` | the existing keyshim, plus a fix (ARM `getpeername` = 287) and *reserved gestures* |
| `../overlay/plugins/{pluginctl,supervisor.sh,lib.sh}` | the plugin runtime, **unchanged** |
| `gxmenu/` | the menu: a Qt 4 QWS client window of the stock `GlassesUI` |
| `device/` | boot glue installed to `/local/gxos` (`grd.sh`, `menu.sh`, `plugins.sh`, `pluginctl` wrapper) |
| `gxkey/` | test tool: sends a key press like `fpv_grd_service` does, obeying grabs/reservations |
| `install.sh`, `uninstall.sh` | on-device installer / uninstaller |
| `build.sh` | host build (zig) → `dist/gxos-x.tar.gz` |

## Why a different menu on the X

The V1 `modmenu` draws straight into the framebuffer. On the X the stock UI is a
**Qt 4.8.7 QWS server** (`GlassesUI -qws`) that repaints its own windows, so the
framebuffer menu flickered and the stock menus showed through it. `gxmenu`
instead connects to that server as a normal client window (always on top,
translucent, using the firmware's own fonts): no flicker, and the stock UI keeps
running untouched. It renders an HTML table into a `QLabel`; the firmware Qt has
no stylesheets.

There is no Qt SDK for the firmware, so `qt4abi.h` declares just the classes and
non-virtual methods used, with opaque, oversized object storage. Rules that
matter (each one cost a crash to learn):

- `QFlags` and `QString` need a user-provided copy constructor/destructor in the
  declaration so they are passed by invisible reference, like the real ones.
- Link with `-z lazy`. With `BIND_NOW` the firmware's glibc 2.21 `ld.so`
  crashes while relocating the program.
- Exit with `_exit()`: running the Qt/QWS client teardown on this firmware fails
  (`QWSLock` EINVAL, then a `free()` abort and a spinning process).

`build.sh` links against stub `libQtGui.so.4`/`libQtCore.so.4` generated from
`gxmenu/qt4-symbols.txt`, so no vendor files are needed. With `QT_LIB_DIR`
pointing at the real libraries (copied off the goggles) it also checks that every
imported symbol exists in them.

## Keys and the open gesture

Key codes are the V1 ones (UP 0, DOWN 1, MIDDLE 4, RECORD 6, BACK 7; flag 1 =
long press). On the X a long BACK switches the video input, so the menu opens
with a **long UP** by default (`GXMENU_TRIGGER` in `/local/gxos/menu.conf`).

A long UP on the stock UI opens a **hidden factory IR-sensor calibration page**
("ADC Value / save"); pressing MIDDLE there writes the live reading to
`/factory/fact_calib.json` as `iradc_threshold` (the proximity sensor that wakes
the screen). So `gxmenu` *reserves* its gesture in the keyshim
(`/tmp/keyreserve`): while the menu process lives, that gesture never reaches
`GlassesUI`. While the menu is open it also holds a normal grab (`/tmp/keygrab`).
Old versions of the calibration file are recoverable from the JFFS2 nodes of the
`factory` partition (`/dev/mtd5ro`) if it is ever overwritten by accident.

## Boot and safety

`install.sh` changes one line of `/local/shell/run.sh`:

```sh
( /local/gxos/grd.sh $BOARD_VER || fpv_grd_service $BOARD_VER ) &
```

`grd.sh` execs `fpv_grd_service` with the keyshim preloaded. After 45 s, if the
service and `GlassesUI` are alive, the boot counts as healthy and it starts the
menu and the plugin supervisor. Each of the three parts has its own counter and
turns itself off after two boots in a row in which the stock UI died after it
started. Plugin pids, locks and logs live in `/tmp/gxos-rt` (RAM); plugins and
their state live in `/local/gxos/plugins`. The menu is only started while the
keyshim is active.

## Build and test

```sh
ZIG=/path/to/zig ./build.sh                  # zig 0.13+; tested with 0.17.1
QT_LIB_DIR=/path/to/firmware/qt/lib NM=llvm-nm ZIG=... ./build.sh   # + symbol check
```

`install.sh` runs `shimtest` against a test build of the keyshim (own ports and
control files) before writing anything: 20 checks, all passing on the X.
Tested on hardware: uninstall restores `run.sh` byte-for-byte, install/reinstall,
autostart after reboot, open/navigate/close with the real buttons, plugin
start/stop from the menu. Not tested yet: installing from an SD card.
