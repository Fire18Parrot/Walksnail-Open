---
layout: page
title: Install
---

OpenSnail adds a plugin layer and two menus to the **Walksnail Avatar HD Goggles
V1** (Fat Shark Dominator HD) without touching the verified boot chain. This
page is the step-by-step install from the work that is known to run on hardware.

![OpenSnail architecture](images/architecture.svg)

## Status

| Part | State |
|---|---|
| Plugin layer / `pluginctl` | working on the goggles |
| Web mod menu (`webui`, port 8080) | working |
| On-screen mod menu (`modmenu`) | working; brief OSD flicker |
| SD boot with a custom initramfs | verified, no flash writes |
| Full `userapp` JFFS2 image | built and host-verified; optional |
| VTX research / raw-IQ work | research only, see [`analysis/vtx-root.md`](https://github.com/Fire18Parrot/OpenSnail/blob/main/analysis/vtx-root.md) |

## What you need

- Goggles V1 on the 39.44.18 userland with the known `artosyn` root kernel
  (the alpha or patched `gnd2426` kernel; see the flash guide).
- A USB **data** cable. The goggles expose RNDIS at `192.168.3.100`; the host
  side is `192.168.3.1/24`.
- A microSD card with a FAT partition for the SD kit.
- Optional, for recovery: a **3.3 V** USB-UART adapter at 115200 8N1.

## Install flow

![Install flow](images/install-flow.svg)

## 1. Install the plugin layer (recommended)

This is the normal install and does not write any flash partitions. It only
adds files under `/local/plugins` and one boot hook in `/local/shell/run.sh`.

On the host, copy the SD kit to the card root:

```sh
cp flash/modmenu-sd/plugins.tar.gz       /path/to/sdcard/
cp flash/modmenu-sd/install-modmenu.sh   /path/to/sdcard/
sync
```

Put the card in the goggles and open a root shell (SSH or the serial console):

```sh
sh /record/install-modmenu.sh
```

The installer:

1. extracts `plugins/` into `/local/plugins`,
2. adds `pluginctl boot` to `/local/shell/run.sh` (backup `run.sh.bak`),
3. installs and enables `modmenu` and `webui`,
4. starts the supervisor.

Verify:

```sh
/local/plugins/pluginctl list
/local/plugins/pluginctl doctor
```

You should see `modmenu` and `webui` with `AUTO yes` and a running PID. If the
installer is not on `/record`, pass the archive path:

```sh
sh /record/install-modmenu.sh /record/plugins.tar.gz
```

## 2. Use the web mod menu

Open the private USB link in a browser:

**http://192.168.3.100:8080/**

- system status (kernel, uptime, free space)
- plugin table with start / stop / restart
- `/record` and `/local` file browser
- run `*.sh` in the background and view the log

There is **no authentication**; keep it on the USB link. Stop it with:

```sh
/local/plugins/pluginctl stop webui
```

## 3. Use the on-screen mod menu

Hold **BACK** until the service's long-press fires (about 1–2 s). The menu is
drawn over the live UI; `GlassesUI` keeps running.

| Key | Action |
|---|---|
| UP / DOWN | move |
| MIDDLE | select |
| BACK | back / close |
| BACK long | open the menu |

The menu offers plugins, `/record` and `/local` file browsing, running `*.sh`,
and an Exit entry. The stock UI repaints its OSD over the menu every few
seconds, which shows as a brief flicker.

![Stock UI](images/stock-ui.png)

![On-screen mod menu](images/modmenu.png)

## 4. Optional: SD boot (no flash writes)

Use this for development or recovery. It boots the stock kernel with **our**
initramfs from the SD card and drops to a root shell; `reset` returns to the
stock flash firmware.

Copy these files to the FAT root of the SD card:

- `kernel.img`
- `dtb.img`
- `opensnail-initrd.img`

At the U-Boot prompt:

```text
setenv initrd_high 0xffffffff
setenv bootargs console=ttyS0,115200,earlyprintk loglevel=1,quiet ddr_type=4 ddr_freq=2133 ddr_width=32 mem=0x20000000@0x80000000 mtdparts=40c00000.qspi:64k@0(romcode),512k(spl0),512k(spl1),64k(gpt),2M(factory),3584K(logo),64K(env0),64K(env1),256K(optee0),256K(optee1),512K(uboot0),512K(uboot1),8M(kernel),64K(dtb),29824K(userapp),6M(a7_rtos) part_info=3927 rdinit=/opensnail-init
fatload mmc 0:1 0x83000000 kernel.img
fatload mmc 0:1 0x85000000 opensnail-initrd.img
fatload mmc 0:1 0x83800000 dtb.img
bootm 0x83000000 0x85000000 0x83800000
```

`setenv` is RAM-only; repeat it after each power cycle unless you `saveenv`
(which writes flash). If `mmc 0:1` is not the SD FAT partition, use the values
from `mmc list` / `mmc part`.

## 5. Optional: full userapp image (advanced)

This writes the OpenSnail `userapp` JFFS2 image to both `userapp` slots in
U-Boot. It is **optional** (the plugin install above does not need it) and the
sequence is host-verified but should be treated as advanced: a bad QSPI write
can leave the goggles unbootable. Keep the stock recovery image and the UART
adapter available.

The image is `work/userapp0_opensnail_full.img`, 13 MiB, padded to the partition
size. Copy it to the SD card as `opensnail-userapp.img`. At the U-Boot prompt:

```text
qspi probe 50000000 slow 4b
mmc dev 0
fatload mmc 0:1 0x82000000 opensnail-userapp.img
qspi update 0x82000000 0x1060000 0xD00000
fatload mmc 0:1 0x82000000 opensnail-userapp.img
qspi update 0x82000000 0x1D60000 0xD00000
reset
```

Do not continue after any probe/load/erase/write/verify error. Full details,
hashes and the recovery commands are in
[`flash/README.md`](https://github.com/Fire18Parrot/OpenSnail/blob/main/flash/README.md).

To restore the stock `userapp`, flash the padded stock image to both slots with
the same commands (`stock-userapp-recovery.img` instead of
`opensnail-userapp.img`).

## SSH / USB networking

Set the host interface that appears when the goggles are connected to
`192.168.3.1/24`; the goggles are `192.168.3.100`.

```sh
ssh root@192.168.3.100
# password: artosyn (known alpha / patched kernel)
```

If SSH is unavailable, use the UART console (115200 8N1) or the SD boot root
shell.

## Troubleshooting

- `pluginctl doctor` checks the layer and supervisor.
- Logs: `/local/log/plugins/supervisor.log`, `/local/log/plugins/modmenu.log`,
  `/local/log/plugins/webui.log`.
- Web UI does not load: confirm `ip addr` on `usb0`/RNDIS is `192.168.3.100`
  and that `webui` is running (`pluginctl list`).
- Stock keys stop working after a manual `GlassesUI` restart: the old UI
  threads can hold UDP port 6222. **Do not kill/restart `GlassesUI`**; power
  cycle the goggles.
- Menu flicker is the stock UI repainting its OSD over the menu.
- To disable a plugin at boot:

```sh
/local/plugins/pluginctl disable webui
/local/plugins/pluginctl disable modmenu
```

## Scope

The verified boot chain, kernel, DTB, U-Boot, OP-TEE and RTOS are not modified by
the plugin install. The on-screen menu only reads the keypad UDP stream and
writes opaque pixels into `/dev/fb0` while `GlassesUI` keeps running.
