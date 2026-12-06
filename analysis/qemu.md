# Running the V1 firmware under QEMU

Two very different questions are involved: (1) booting the full firmware image
under an emulated AR9201, and (2) running the ARM userspace. The second works
and produces useful evidence. The first now reaches **late kernel init** on a
purpose-built minimal machine (`-M artosyn`); it stops at the RTOS/ICC
handshake, not at the console.

## Full-system boot: partial (custom `-M artosyn` machine)

A minimal AR9201 machine was added to a local QEMU checkout
(`work/qemu/src/hw/arm/artosyn.c`, built as `work/qemu/src/build/qemu-system-arm`).
It models only what the console path needs:

| Block | Address | Model |
|---|---|---|
| RAM | `0x80000000` | `-m` sized |
| GICv2 (dist/cpu/hyp/vcpu) | `0x2c001000` / `0x2c002000` / `0x2c004000` / `0x2c006000` | `arm_gic` rev 2 |
| UART0 | `0x40500000` | 16550, reg-shift 2, 32-bit, little-endian |
| sysctl / pinshare / baseband | `0x60400000` / `0x60633000` / `0x60680000` | unimplemented (reads 0) |

Generic-timer PPIs are wired to INTIDs 26/27/29/30 and the UART IRQ to GIC line
17 (`SPI 49 - 32`), matching the V1 DTB. The kernel must be given a DTB whose
root `compatible` includes `artosyn,sirius-demo` (the kernel's only `machine_desc`,
`dt_compat` at VA `0x80601518`); `tools/qemu/patch-dtb.sh` rewrites the Sky DTB
into `work/qemu/artosyn-bringup.dtb`.

**Result: the stock Gnd kernel boots.** `work/gnd2426_extracted/kernel.img`
(uImage, load/entry `0x83000000`, Linux 4.9.38, Jul 2022 — the newest ground
kernel, and the one a V1 running 39.44.18 actually uses) prints ~380 lines of
real console output and reaches `console [ttyS0] enabled`:

```sh
tools/qemu/run-artosyn.sh                       # uses gnd2426 kernel by default
tools/qemu/firmware-test.sh bringup             # same, via the harness
# -> "Linux version 4.9.38 ...", "OF: fdt:Machine model: Artosyn, Sirius Development Board"
```

The patched kernel `work/gnd39/kernel_artosyn.img` (root hash changed to the
`artosyn` one; see `old-firmware-root.md`) boots identically: 383 lines, same
normalized console output, same late-init stop. Only the per-boot Ethernet MAC
and timing values differ.

### Where it stops, and why

`initcall_debug` shows the last initcall is `alsa_sound_last_init` returning 0;
the kernel never prints `Freeing unused kernel memory`, i.e. it is stuck in
`wait_for_device_probe()` — a driver probe never returns.

Stopping the VM and reading the PC localises it to a `wfe` mailbox spin:

```text
0x8061e81c  wfe
0x8061e820  ldrh  r3, [r2]      ; r2 = 0x80e5f0a4 (shared RAM)
0x8061e824  cmp   r1, r3
0x8061e828  bne   0x8061e81c    ; wait for [0x80e5f0a4] == 0x88
```

This is the Linux side waiting on the **AR9201 RTOS via the ICC mailbox**
(shared-RAM doorbell). In real hardware the `a7_rtos` image answers; QEMU has
no co-processor, so the value never arrives. NOPing the `bne` in live memory
lets boot continue to `t=1.73s`, where it then faults at `0x809182fc` because
the driver proceeded without the RTOS and touched a missing device.

Getting to a shell therefore needs the ICC/RTOS side **emulated or stubbed**
(the command words and RPC IDs are catalogued in `analysis/baseband-interface.md`
and `analysis/baseband-cli.md`), not just a single wait skipped. The machine and
DTB are checked in so this can be iterated.

### The kernel payload is a self-extracting zImage

`kernel.img`'s uImage header says "not compressed", but the payload is a
**zImage**: a small decompressor stub followed by an **LZ4**-compressed kernel
(LZ4 stores literals verbatim, which is why strings such as `Linux version
4.9.38` are readable inside the file). QEMU loads it raw at `0x80010000`; the
stub decompresses the real kernel to its link address `0x80008000` and jumps.

Consequence for analysis: **live code at runtime does not match the file
bytes** (a 64-byte dump around the stuck `wfe` is found nowhere in
`kernel.img`), so patching the wait loop means either patching the compressed
stream or, more simply, dumping the decompressed kernel out of guest RAM after
boot and using *that* as a raw `-kernel` (loaded at `0x80008000` via a biased
`loader_start`). The Sky `work/sky_extracted/vmlinux.bin` (linked `0x80008000`)
is exactly such a decompressed inner kernel.

### Earlier `-M virt` attempts (superseded)

| Attempt | Result |
|---|---|
| `-machine virt -cpu cortex-a7 -smp 1 -m 1G -kernel vmlinux.bin -dtb dtb0.img` | no serial output, hangs |
| `-machine ast2600-evb -smp 2` | hangs, no useful output |

These fail because no QEMU machine matched the kernel's `machine_desc` and none
exposes the AR9201 memory map / UART; the custom machine fixes both.

## User-mode emulation: working

The V1 `userapp` tree and the recovered Sky initramfs form a complete armhf
root filesystem. Its libc is glibc **2.21**, matching the target. Running its
binaries under `qemu-arm-static` works.

Setup (details in `tools/qemu/README.md`):

1. `apt` is not usable on this host and `sudo` needs a password, so the static
   emulator is extracted from Debian's `qemu-user-static` (bookworm) `.deb`
   without root.
2. A bubblewrap sandbox makes the recovered tree the filesystem root, so guest
   absolute paths (`/dev`, `/tmp`, `/local`) cannot touch the host.
3. `work/sky_extracted/initramfs` supplies `/lib`, `/bin/busybox`, loader and
   init scripts; `work/fs/userapp` is overlaid at `/local`.

Confirmed working examples:

```text
/local/usr/bin/boot_assist            -> "image file or image dev path, memory layout cjson file"
/local/usr/bin/bb_cfg                 -> "open otp dev failed"
/local/usr/bin/fpv_grd_service        -> "ar_bb_open open failed, fd -1."
/local/usr/bin/ar_dsp_bootup          -> "Usage: ar_dsp_bootup [0,1,2,3] [/mnt/ceva0.bin]"
/local/usr/bin/pin_share_config       -> pin-share usage text
/local/usr/bin/fpv_inf_test           -> camera/ISP test usage text
/local/usr/bin/lowdelay, lowdelay_net -> arcast low-latency transport usage
/local/usr/bin/test_pwm               -> PWM test usage
```

## Syscall tracing surfaced the baseband ABI

With fake regular files bound over `/dev`, the opens succeed and `qemu -strace`
prints the ioctl request codes (the ioctls then return `ENOTTY`, which is fine).

### Device opens

| Binary | Device | Flags |
|---|---|---|
| `fpv_grd_service` | `/dev/baseband` | `O_RDWR|O_DSYNC|O_SYNC` |
| `bb_cfg`, `bb_match` | `/dev/ar_otp` | `O_RDWR` |
| `lowdelay`, `lowdelay_net` | `/dev/ar_lancher` | `O_RDWR` |
| `ar_display_ctl` | `/dev/ar_display` | `O_RDWR` |
| `boot_assist` | `/dev/mem` | `O_RDWR|O_DSYNC|O_SYNC` |

### Baseband ioctls (`/dev/baseband`)

| Request | Decoded | Size | Observed use |
|---|---|---:|---|
| `0xc00c4110` | `_IOWR('A', 0x10, 12)` | 12 B | called once during `ar_bb_open` |
| `0xc1084106` | `_IOWR('A', 0x06, 264)` | 264 B | called in a loop with 0x110-byte stride, per slot/channel |

The 264-byte command is invoked many times in a row with argument pointers
increasing by `0x110`, which matches per-channel configuration being pushed to
the baseband after open. The 12-byte command is likely an open/init control.

### Related Artosyn ioctls

| Device | Request | Decoded |
|---|---|---|
| `/dev/ar_lancher` | `0xc108410f` | `_IOWR('A', 0x0f, 264)` |
| `/dev/ar_display` | `0xc108410f` | `_IOWR('A', 0x0f, 264)` |

The shared 264-byte, `'A'`-type ioctl shape suggests a common Artosyn
driver message layout; the 12-byte baseband control is distinct.

## UI (`GlassesUI`) attempt

The stock Qt app was run against a virtual framebuffer to see how far the UI
gets:

- `GlassesUI` loads all its libraries, selects Qt's `QLinuxFbScreen` QWS screen
  driver, and maps a 1920x1080x32 `MAP_SHARED` framebuffer once
  `FBIOGET_FSCREENINFO`/`FBIOGET_VSCREENINFO` are answered (a small
  `LD_PRELOAD` shim, `tools/qemu/fbfake.c`, supplies those and maps a real
  backing file).
- It prints `Cannot open input device '/dev/tty0'` (no input device) and then
  hot-loops on missing `/dev/baseband` replies (`ar_bb_recv_msg_acquire`,
  `ar_bb_get_cur_device_info`), at millions of iterations per second.
- The framebuffer stays all zero: the UI does not paint a frame because it
  depends on live baseband device/link state and input. This is not a QEMU
  limitation of the framebuffer (that path works); it is missing hardware
  services.

Getting an actual rendered UI would require emulating the baseband command
protocol (the command words and RPC message IDs in
`analysis/baseband-interface.md` are the starting point) and supplying input
events, or making the relevant threads tolerate "no device" without
busy-waiting. The harness and shim are in `tools/qemu/` so this can be
iterated.

## What this enables

- **Interface decoding**: bind fake devices, run the real binaries, and read the
  exact ioctl codes, sizes and call order. This is now the fastest route to the
  Linux <-> driver contracts.
- **Deeper execution**: a small shim library passed via `LD_PRELOAD` (or a fake
  device that answers ioctls) can advance a service past `ar_bb_open` and expose
  later behaviour, without hardware.
- **Regression checking**: rebuilt `userapp` binaries and the plugin layer can be
  smoke-tested in the same sandbox.

## Reproduce

```sh
# 1. guest root
rm -rf /tmp/opencode/v1root
cp -a work/sky_extracted/initramfs /tmp/opencode/v1root
cp -a work/fs/userapp/. /tmp/opencode/v1root/local/

# 2. emulator (see tools/qemu/README.md for the .deb URL)
# 3. run
tools/qemu/run-arm.sh /local/usr/bin/fpv_grd_service
ST=1 tools/qemu/run-arm.sh /local/usr/bin/fpv_grd_service
```

The sandbox is read-only over the guest root except for a fresh `/tmp`; no host
paths outside `/tmp/opencode` are modified.

## VTX (Sky) firmware: U-Boot boots fully, kernel reaches further, new deadlock

Everything above was against the Gnd/V1 firmware's kernel. Doing the same with
the VTX's own `sky394418/uboot0.img` and `kernel0.img` needed one board-model
change and turned up a second, different deadlock.

### Board-model change: raw firmware boot via the generic loader

`artosyn_init()` used to call `arm_load_kernel()` unconditionally, which only
understands zImage/uImage-style Linux boot and would error out or do nothing
useful with no `-kernel` given. It's now gated:

```c
if (machine->kernel_filename) {
    arm_load_kernel(ARM_CPU(cpu), machine, &s->bootinfo);
}
```

With no `-kernel`, raw firmware (SPL/U-Boot) can be injected at its real link
address via QEMU's generic loader instead, with the CPU's reset PC pointed
straight at it: `-device loader,file=...,addr=...` + `-device
loader,addr=...,cpu-num=0`. `tools/qemu/run-vtx.sh uboot|kernel <image>` wraps
both modes.

### U-Boot: boots and runs fully interactively, byte-for-byte matching real hardware

`sky394418/uboot0.img` carries a 64-byte "OTRA" header whose bytes `0x0c-0x0f`
are the LE u32 load address (`0x81c00000` for this build, confirmed against
the image size field too); stripping the header and loading the rest there
with the CPU reset PC set to the same address is enough — no SPL/miniloader
emulation needed, because the image is fully position-dependent code that
doesn't expect prior hardware init beyond an early UART.

Result: identical behavior to the real UART debug-pad console (see
`uboot-password.md` for the password-check details this let us verify live):
same banner (`U-Boot 2017.07Arto (Apr 18 2026 - 10:59:05 +0800)`), same
`Hit Enter key to stop autoboot`, drops to a working `=>` shell, and any
non-blank command triggers `### Please input uboot password: ###` exactly
like the physical unit.

### Kernel: reaches deep into driver probing, then a different hang

`kernel0.img` is a uImage-wrapped, self-extracting zImage (load/entry
`0x83000000`, Linux 4.9.38). Booting it the normal way (`-kernel`/`-dtb`,
*not* the raw loader) needs a matching DTB; the VTX's own recovered DTS
(`tools/qemu/sky-vtx.dts`, originally `work/opencode-scratch/out.dts` —
compatible `artosyn,sirius-demo`) compiles with `dtc` after one fix (an
`interrupt-parent` property had ended up after a subnode, which `dtc`'s text
parser rejects; moved it back above `memory@80000000`).

With that DTB, the kernel reaches **much further** than the Gnd kernel above:
full CPU/MMU bring-up, network stack init, and almost every platform driver
probe (Ethernet, dwc3/USB, Type-C/tcpc, i2c core, MMC/SDHCI, PWM) — using only
the unimplemented-device catch-all for anything not explicitly modeled.

It then hangs, every run, right after `hctosys: unable to open rtc device
(rtc0)`, with zero further output even after 40s wall time. Attaching GDB to
the stalled guest:

```text
0x805c4338 in ?? ()
=> 0x805c4338:  ldrh  r3, [r2]
   0x805c433c:  cmp   r1, r3
   0x805c4340:  bne   0x805c4334
   0x805c4344:  dmb   ish
```

That's ARM Linux's ticket-spinlock busy-wait (`arch_spin_lock`), with no
timeout — a genuine deadlock, not a slow probe. Disabling the `mmc@42000000`
and `sdhci@64500000` DTB nodes (`status = "disabled"`) to rule out an MMC
card-detect poll loop changes nothing: identical hang, same point. The
backtrace past the spinlock is unreliable (no kernel symbols available for
this exact build — `work/sky_extracted/vmlinux.bin` is a raw/compressed dump,
not an ELF `nm`/`objdump` can read), so the actual lock holder isn't pinned
down; the most likely candidate given probe order is `wait_for_device_probe()`
blocking forever on a deferred I2C PMIC (`da9062@58`) that our I2C controller
stub can never really complete a transaction with. Not pursued further this
session; the next step would be disabling that node the same way as MMC/SDHCI
above, or implementing enough of the DW I2C controller to complete a transfer.

### Environment note (unrelated to the board model)

A from-scratch rebuild of this checkout can fail with `fatal error:
standard-headers/linux/virtio_config.h: No such file or directory` — some
`subprojects/{libvduse,libvhost-user}/standard-headers/linux` and similar
symlinks had been flattened into plain-text files (containing the link target
as a string) by a prior copy/archive step, not a real source change.
`git checkout -- <path>` on the affected files restores them as real symlinks
and fixes the build; `git status` flags them as type-changed (`T`).
