# modmenu

Hold **BACK** (the service's long-press, about 1–2 s) to open an on-screen menu:

- **Plugins** — list `/local/plugins/*`, start / stop / restart via `pluginctl`
- **Files: /record** and **Files: /local** — browse directories, run `*.sh`
- **Run /record/modmenu.sh** — a fixed drop-in script
- **Exit** / BACK — return to the stock UI

## How it works

`fpv_grd_service` sends every key as a 3-byte UDP datagram on loopback:

```
127.0.0.1:6222    40 <key> <flag>
key:  0=UP 1=DOWN 4=MIDDLE 6=RECORD 7=BACK
flag: 0=normal 1=long-press
```

`GlassesUI` is the stock consumer and opens its own menu on MIDDLE. `modmenu`
does **not** bind 6222; it sniffs the packets with `AF_PACKET` on `lo` plus a
small BPF filter, so the stock UI keeps receiving keys normally.

The menu is drawn straight into `/dev/fb0` while `GlassesUI` keeps running:

- the panel composites fb0 with alpha, so menu pixels must have `alpha=0xff`;
- `GlassesUI` rotates three 1280×720 buffers, so all of them are painted;
- the UI keeps repainting its own OSD over the menu, which causes the menu to
  flicker for a frame every few seconds;
- on open the three buffers are snapshotted and on close they are restored.

**Never SIGSTOP, SIGKILL or restart `GlassesUI`.** Its threads can get stuck in
`icc_receive` (D-state) and keep `127.0.0.1:6222` bound after death; a new UI
then cannot bind the port and all stock keys stop working. Only a power cycle
clears that state.

## Behaviour and safety

- BACK is ignored for 2 s after opening and 1.5 s after closing, so the
  service's trailing press/release packets cannot close the menu immediately.
- Slow work (16 MB snapshot/draw) stays out of the key-drain loop; otherwise
  loopback duplicates slip past the dedupe window.
- The menu exits automatically after 10 min idle and restores the UI.
- It takes an `flock` on `/tmp/modmenu.lock`, so it cannot run twice.
- No `/dev/mem`, no ADC access, no UI signals.

## Persistent code

- `/record/modmenu-boot.sh` runs once when the plugin starts (even if the menu
  is never opened), with output in `/record/modmenu-boot.log`.
- `/record/modmenu.sh` is available from the menu's main page.
- Scripts launched from the file browser run in the background with output in
  `/record/modmenu-<name>.log` (or `/tmp` if `/record` is not mounted).

## Build

The binary is static ARM (musl), built from `src/`:

```sh
cd src
make CC=/path/to/arm-linux-musleabihf-gcc
```

`bin/modmenu` was built with `arm-linux-musleabihf-gcc 11.2.1`
(`-static -no-pie -O2`).

Self-tests (host, with `qemu-arm-static`):

```sh
qemu-arm-static bin/modmenu --list /record
qemu-arm-static bin/modmenu --render /tmp/modmenu.ppm
# on the goggles: print key packets for 20 s
bin/modmenu --probe 20
```

## Install

```sh
cp -a plugin-layer/overlay/plugins/examples/modmenu /media/card/plugins/
# on the goggles:
pluginctl install /record/plugins/modmenu --enable
pluginctl start modmenu
```

Or install it into the `userapp` tree and rebuild the JFFS2 image. It needs
`/dev/fb0` and the stock `fpv_grd_service` running.
