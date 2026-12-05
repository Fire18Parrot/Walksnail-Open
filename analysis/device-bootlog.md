# Live V1 boot log (UART capture)

Confirmed from a real unit booting normally (autoboot not interrupted).

## Build mismatch vs the OTA we analyzed

| Component | Device log | `Avatar_Gnd_39.44.18.img` |
|---|---|---|
| ROM code | `V1.01-Oct 24 2017-10:54:53` | `V1.01-Mar  3 2026-12:16:09` |
| SPL | `SPL 2017.07Arto (Mar 03 2026 - 14:22:50)` | `U-Boot SPL 2017.07Arto (Apr 18 2026 - 10:45:37)` |
| U-Boot | `U-Boot 2017.07Arto (Mar 03 2026 - 14:22:50 +0800)` | `U-Boot 2017.07Arto (Apr 18 2026 - 10:45:37 +0800)` |

The unit is running a **different (earlier) build** than the OTA in this repo.
Offsets and layout still match, but the U-Boot password digest and some code may
differ. Any U-Boot patch must use the device's own `uboot0`, not the OTA's.

## Hardware and flash

- Winbond `w25q512jveiq`, 64 MiB QSPI NOR, 4-byte addressing, quad mode.
- `gpt0 is valid, version: 1`; `part_info=27479` (0x6B57).
- SPL loads `uboot.nonsec` with **checksum only** (nonsec path), matching
  `bootm_boot_mode=nosec` / `verify=0`.

## Kernel MTD layout (from bootargs)

```text
40c00000.qspi:64k@0(romcode),512k(spl0),512k(spl1),64k(gpt),2M(factory),
3584K(logo),64K(env0),64K(env1),256K(optee0),256K(optee1),512K(uboot0),
512K(uboot1),8M(kernel),64K(dtb0),64K(dtb1),13M(userapp0),13M(userapp1),
15M(uiapp),6M(a7_rtos)
```

Absolute offsets (cumulative, from 0):

| Partition | Offset | Size |
|---|---:|---:|
| romcode | 0x0 | 0x10000 |
| spl0 | 0x10000 | 0x80000 |
| spl1 | 0x90000 | 0x80000 |
| gpt | 0x110000 | 0x10000 |
| factory | 0x120000 | 0x200000 |
| logo | 0x320000 | 0x380000 |
| env0 | 0x6a0000 | 0x10000 |
| env1 | 0x6b0000 | 0x10000 |
| optee0 | 0x6c0000 | 0x40000 |
| optee1 | 0x700000 | 0x40000 |
| uboot0 | 0x740000 | 0x80000 |
| uboot1 | 0x7c0000 | 0x80000 |
| kernel | 0x840000 | 0x800000 |
| dtb0 | 0x1040000 | 0x10000 |
| dtb1 | 0x1050000 | 0x10000 |
| userapp0 | 0x1060000 | 0xd00000 |
| userapp1 | 0x1d60000 | 0xd00000 |
| uiapp | 0x2a60000 | 0xf00000 |
| a7_rtos | 0x3960000 | 0x600000 |

This matches the Walksnail-Open flash plan (`userapp0` `0x1060000`, `userapp1`
`0x1D60000`, `env0` `0x6a0000`, `uboot0` `0x740000`).

## Runtime observations

- Bootargs from the device add `ddr_type=4 ddr_freq=2133 ddr_width=32
  mem=0x40000000@0x80000000` and the full `mtdparts`/`part_info`.
- U-Boot prints `Hit Enter key to stop autoboot` and, when not interrupted,
  regenerates the bootcmd and boots the kernel — **no password prompt during
  normal boot**. The digest prompt is only on console entry.
- Kernel banner `Sirius`; rootfs/UI unpack from `/gui`; `art_sirius login:`
  getty; services start (`boot_assist`, CEVA file-op threads, RNDIS+HID).
- One transient `mount: mounting /dev/mtdblock16 on /local failed: Invalid
  argument` before `/local` came up; `/local` services nonetheless ran.
- Board/hw: `CUR_BOARD_TYPE:SINK`, `HW_VER=18`, `fpv_type 0`.

## Implications

1. The password-crack target from the OTA may not equal the device's digest;
   dump the device's `uboot0` (read-only) to get the exact 16 bytes if a read
   channel exists.
2. The SPL accepts non-secure `uboot` with a checksum, so a patched U-Boot is
   viable on the write channel.
3. The default boot path never asks for the token; only the interactive console
   does. Changing `bootcmd` in `env0` (CRC-only) would avoid the console.
