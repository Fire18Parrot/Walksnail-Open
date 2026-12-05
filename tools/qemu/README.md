# QEMU harness for the V1 firmware

Two modes:

- **User mode** (`qemu-arm-static` + bubblewrap): runs the recovered ARM
  userspace — services, usage text, syscall traces, the Qt UI — and now also
  the root config tools against a *virtual SD card*.
- **System mode** (`-M artosyn`, a minimal AR9201 machine added to a local QEMU
  checkout): boots the stock ground kernel to late init (see `analysis/qemu.md`).

## Quick start (config-driven)

Edit `tools/qemu/qemu.conf`, then:

```sh
tools/qemu/firmware-test.sh doctor         # verify config + artifacts exist
tools/qemu/firmware-test.sh setup          # build the guest root
tools/qemu/firmware-test.sh arm /local/usr/bin/boot_assist
tools/qemu/firmware-test.sh strace /local/usr/bin/fpv_grd_service
tools/qemu/firmware-test.sh ui
tools/qemu/firmware-test.sh smoke          # battery of stock binaries
tools/qemu/firmware-test.sh bringup        # boot the stock kernel on -M artosyn
tools/qemu/firmware-test.sh system 20      # best-effort full boot (hangs today)
```

`qemu.conf` holds every path/option (guest root, emulator, fake devices, shim,
and the system-mode machine/kernel/dtb/append). `firmware-test.sh` is the single
entry point; `run-arm.sh`/`run-ui.sh` remain as lower-level helpers.

## Files

| File | Purpose |
|---|---|
| `qemu.conf` | all settings consumed by `firmware-test.sh` |
| `firmware-test.sh` | entry point: `doctor`, `setup`, `arm`, `strace`, `ui`, `smoke`, `bringup`, `system` |
| `setup-root.sh` | build `work/qemu/v1root` from the Sky initramfs + V1 `userapp` + Qt libs |
| `run-arm.sh` | run one ARM binary; `ST=1` enables `-strace`, `PRELOAD=...` sets the shim, `RECORD/FACTORY/LOCAL=dir` bind virtual `/record`, `/factory`, `/local` |
| `run-artosyn.sh` | boot the stock kernel on the local `-M artosyn` QEMU machine |
| `artosyn.c` | source of the `-M artosyn` machine (GPL-2.0-or-later, QEMU) |
| `artosyn-machine.patch` | adds `artosyn.c` + the `hw/arm/meson.build` line; applies to QEMU `v11.2.0-rc3` |
| `patch-dtb.sh` | rewrite the Sky DTB into `work/qemu/artosyn-bringup.dtb` (adds the matching `machine_desc` compatible) |
| `run-ui.sh` | run `GlassesUI` against the virtual framebuffer |
| `fbfake.c` / `fbfake-arm.so` | ARM `LD_PRELOAD` shim: fake `/dev/fb0` ioctls, throttle baseband polling |

Command-line options above were checked against current QEMU docs (Context7).

The static emulator lives at `work/qemu/bin/qemu-arm-static`. If it is missing,
`setup-root.sh` prints the Debian bookworm `.deb` fetch line (the trixie
`qemu-user-static` package is a symlink-only transitional package).

## Build the system-mode emulator (`-M artosyn`)

The machine is one new source file plus a one-line meson entry, developed
against QEMU **v11.2.0-rc3**:

```sh
git clone https://gitlab.com/qemu-project/qemu.git
cd qemu
git checkout v11.2.0-rc3
git apply /path/to/Walksnail-Open/tools/qemu/artosyn-machine.patch
mkdir build && cd build
../configure --target-list=arm-softmmu --disable-werror --disable-docs \
  --disable-tools --disable-guest-agent --disable-gtk --disable-sdl \
  --disable-vnc --disable-spice --disable-opengl --disable-curl \
  --disable-brlapi --disable-curses --disable-virtfs --disable-xen
ninja qemu-system-arm
```

Manual alternative: copy `tools/qemu/artosyn.c` to `hw/arm/artosyn.c` and add

```meson
arm_common_ss.add(files('artosyn.c'))
```

next to the existing `arm_common_ss.add(files('boot.c'))` line in
`hw/arm/meson.build`.

Then point the harness at the built binary:

```sh
QEMUSYS=$PWD/qemu/build/qemu-system-arm tools/qemu/run-artosyn.sh
```

The machine models only RAM, GICv2 and UART0; unmapped blocks (baseband,
sysctl, pinshare) read as zero. It reaches the kernel's late init and stops at
the RTOS/ICC mailbox, as described in `analysis/qemu.md`.

## Build the guest root and emulator

```sh
tools/qemu/setup-root.sh
# or, to fetch the emulator:
cd /tmp && curl -sSLO https://ftp.debian.org/debian/pool/main/q/qemu/qemu-user-static_7.2+dfsg-7+deb12u18+b3_amd64.deb
ar p qemu-user-static_7.2*.deb data.tar.xz | tar xJ
cp usr/bin/qemu-arm-static /home/cynyx/Walksnail-Open/work/qemu/bin/
```

## Run

```sh
tools/qemu/run-arm.sh /local/usr/bin/boot_assist
tools/qemu/run-arm.sh /local/usr/bin/bb_cfg
ST=1 tools/qemu/run-arm.sh /local/usr/bin/fpv_grd_service     # syscall trace
tools/qemu/run-ui.sh                                          # GlassesUI
```

### Virtual SD card (no physical media)

Bind a private host directory at `/record` (the target's SD mount) to drive
root tools that parse card files — see `analysis/exploit-surface.md`:

```sh
mkdir -p work/qemu/v1root/record /tmp/fakecard /tmp/vfactory
printf 'relay=on' > /tmp/fakecard/Avatar_std.txt
printf '{}'       > /tmp/vfactory/user_cfg.json
RECORD=/tmp/fakecard FACTORY=/tmp/vfactory LOCAL=$PWD/work/qemu/v1root/local \
  tools/qemu/run-arm.sh /local/usr/bin/mergeUserConfig2sdk 3 6 0 0
```

`V1ROOT`, `QEMUARM`, `FAKEDEV`, `UIDATA`, `PRELOAD`, `RECORD`, `FACTORY` and
`LOCAL` override the defaults.
`work/qemu/fakedev` holds regular files named after device nodes (`fb0`,
`baseband`, `ar_lancher`, `ar_display`, `ar_otp`, `mem`, ...) bind-mounted over
`/dev`; with them present, `-strace` shows the ioctl request codes even though
the ioctls return `ENOTTY`.

## Rebuild the shim

```sh
clang -target armv7a-linux-gnueabihf -mfloat-abi=hard -mfpu=neon-vfpv4 \
  -O2 -fPIC -shared -nostdlib -fuse-ld=lld \
  -o tools/qemu/fbfake-arm.so tools/qemu/fbfake.c
```

The shim uses raw syscalls (no libc) so it interposes `open`/`ioctl`/`close`
without recursion, answers `FBIOGET_*`/`FBIOPUT_VSCREENINFO`/`FBIOPAN_DISPLAY`/
`FBIOBLANK`, and throttles `/dev/baseband` message polling.
