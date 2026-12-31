# keyshim

`LD_PRELOAD` shim for `fpv_grd_service` so that on-screen tools (modmenu, doom)
can take the glass keys without the stock `GlassesUI` reacting to them.

## Problem

`fpv_grd_service` reports every key to `GlassesUI` as a 3-byte UDP datagram to
`127.0.0.1:6222` (`40 <key> <flag>`). modmenu used to sniff those packets
passively, so the stock UI saw every press too (MIDDLE opened its own menu under
ours). The goggles kernel (4.9) ships no netfilter or tc modules, `GlassesUI`
holds the port, and fpv_grd_service cannot safely be restarted live, so the fix
sits in the sender.

## What it does

The shim wraps `sendto()` and `send()` inside `fpv_grd_service` only:

1. Every key datagram is mirrored to `127.0.0.1:6223` as
   `40 <key> <flag> <grabbed>`. modmenu and doom read keys from there.
2. If a grab is held, the datagram is swallowed and the call reports success,
   so `GlassesUI` never sees it.

A grab is `/tmp/keygrab` containing the owner's PID. The shim honors it only
while `/proc/<pid>` exists, so a crashed or killed owner releases the keys by
itself. Non-key packets and other destinations are untouched.

It is freestanding (raw ARM syscalls, no libc), so a musl-built object can be
preloaded into the glibc armhf service. It references only `__errno_location`.

## Enabling it

`patch-runsh.sh` changes the single line `fpv_grd_service $BOARD_VER &` in
`/local/shell/run.sh` to start with `LD_PRELOAD=/local/plugins/keyshim/lib/libkeyshim.so`.
It is idempotent and applied by `flash/modmenu-sd/install-modmenu.sh` and, through
`tools/add-keyshim.sh`, by both image builders. It takes effect on the next boot. If the library
is missing, ld.so warns and the service starts normally. To undo: restore
`/local/shell/run.sh.keyshim.bak` (or remove the `LD_PRELOAD=...` prefix).

Without the shim, modmenu and doom fall back to the loopback sniff and still
work; the stock UI just also reacts.

## Build and test

```sh
# ARM object
clang --target=arm-linux-gnueabihf -march=armv7-a -mfloat-abi=hard -nostdlib -shared \
  -fPIC -O2 -ffreestanding -fno-stack-protector -fuse-ld=lld -o lib/libkeyshim.so src/keyshim.c
# (arm-linux-musleabihf-gcc with the same flags works too)

# host logic test: x86-64 build of the same source, preloaded into a glibc process
# (the test build uses its own control files, so it can run next to a live shim)
clang -nostdlib -shared -fPIC -O2 -ffreestanding -fno-stack-protector -fuse-ld=lld \
  '-DGRAB_FILE="/tmp/keygrab.test"' '-DRESERVE_FILE="/tmp/keyreserve.test"' \
  -o /tmp/libkeyshim-x86.so src/keyshim.c
gcc -o /tmp/shimtest src/shimtest.c && LD_PRELOAD=/tmp/libkeyshim-x86.so /tmp/shimtest
```

## Reserved gestures

A tool can also reserve one gesture permanently: `/tmp/keyreserve` holds
`<pid> <key> <flag>`. While that PID lives, that exact key/flag pair is
mirrored with `grabbed=1` and never reaches `GlassesUI`; every other key passes.
The Goggles X menu (`plugin-layer/goggles-x`) reserves its open gesture this way,
because on the X a long UP otherwise opens a hidden factory IR-sensor calibration
page whose "save" button rewrites `/factory/fact_calib.json`.

## Status

Run on real hardware (Avatar HD **Goggles X**, firmware 39.44.18): all 20
checks of `shimtest` pass on the device, and it has been preloaded into
`fpv_grd_service` across reboots with the stock keys working normally.

That run found a bug in the original version: the ARM `getpeername` syscall
number was 368 (that is `fanotify_mark`); it is **287**. With 368 the connected
`send()` path never matched, so keys sent that way were neither mirrored nor
swallowed (2 of the checks fail on the device with the old number).

On a **V1** (39.44.27) the shim loads at boot and the stock UI no longer reacts
while the mod menu is open (2026-12-31). The `images-39.44.27-v1` release
includes the shim since v4 (2026-12-31); on v3, `tools/goggles-flash.py plugins` plus one
power cycle adds it. To check that it
is loaded: `grep libkeyshim /proc/$(pidof fpv_grd_service)/maps`.
