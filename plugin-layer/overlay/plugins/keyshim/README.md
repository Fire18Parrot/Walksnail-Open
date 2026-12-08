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
It is idempotent and applied by `flash/modmenu-sd/install-modmenu.sh` and by
`tools/build-userapp-image.sh`. It takes effect on the next boot. If the library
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
clang -nostdlib -shared -fPIC -O2 -ffreestanding -fno-stack-protector -fuse-ld=lld \
  -o /tmp/libkeyshim-x86.so src/keyshim.c
gcc -o /tmp/shimtest src/shimtest.c && LD_PRELOAD=/tmp/libkeyshim-x86.so /tmp/shimtest
```

## Status

Logic verified on a PC (16 checks: mirror, swallow via `sendto` and connected
`send`, lapse on dead owner, pass-through of other traffic, errno). The ARM
object builds clean and exports only `sendto`/`send`. **Not yet run on the
goggles.** Open point: that `fpv_grd_service` delivers keys only through the
`sendto`/`send` imports (its dynamic symbols say so) and that the record
action does not rely on the same path.
