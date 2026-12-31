---
layout: page
title: Walksnail-Open
---

<p align="center"><img src="images/logo/walksnail-open-logo.svg" alt="Walksnail-Open logo" width="112" height="112"></p>

Walksnail-Open is reverse-engineering and open-firmware work for the **Walksnail
Avatar HD Goggles V1** (Fat Shark Dominator HD), built around the Artosyn
**AR9201** SoC.

The goal is to understand the whole firmware first, then add features through a
stable base image that is flashed once and extended with sideloaded plugins.

## What is known

- Firmware `Avatar_Gnd_39.44.18.img` parsed (OTRA v4); all partitions extracted
  and hashed.
- Boot chain mapped end to end: ROM → SPL → U-Boot → Linux Image + DTB →
  initramfs → `run.sh`.
- Baseband RTOS loading and the `a7_rtos` image format are documented, including
  the RTOS CLI and RF/BB register interface.
- The AV8003/AR8003 RF subsystem is mapped: 2.4/5.8 GHz, 1.25–40 MHz,
  BPSK–256-QAM, LDPC/HARQ, 2-chain MIMO, proprietary OFDM.
- A plugin layer lives on the `userapp` partition and is started from `run.sh`.
- The plugin layer and an on-screen menu also run on the **Goggles X**, with no
  flashing; see [Goggles X](goggles-x.html).
- A minimal `-M artosyn` QEMU machine boots the stock kernel to late init.

## Quick start

The V1 installs over its internal micro-USB port, with no soldering. From a Linux PC:

```sh
python3 tools/goggles-usb-root.py check     # read-only test
python3 tools/goggles-flash.py plugins      # mod menu, web menu and plugins
```

Then switch the goggles off and on once. The full guide is [Install](install.html).

![On-screen mod menu](images/modmenu.png)

## Get the source

Everything is on GitHub:

**[github.com/Fire18Parrot/Walksnail-Open](https://github.com/Fire18Parrot/Walksnail-Open)**

The public repository contains the research notes, host tooling, the plugin
layer and the flash/SD-boot procedures. Vendor firmware images and extracted
trees are not redistributed; the notes give the exact offsets and hashes so the
work can be reproduced from a legally obtained image.

## Quick links

- [Install](install.html) — over USB: root, optional 39.44.27 firmware, mod menu
- [UART install](install-uart.html) — the older route through the alpha firmware, and recovery
- [Prebuilt images](prebuilt.html) — release download, hashes, and the from-OTA build
- [Research notes](research.html) — bootchain, baseband, RF, userspace, OTA
- [Plugin API](plugin-api.html) — manifest, lifecycle, CLI, video integration
- [Mod menu](modmenu.html) — hold BACK for an on-screen menu; plugins, files, script runner
- [Web mod menu](webui.html) — browser UI over USB; plugins, files, script runner
- [Wi-Fi mod](wifi.html) — USB Wi-Fi adapter: join your network, SSH, live screen mirror (experimental)
- [Analog](analog.html) — low-resolution analog picture from the receiver gain loop
- [Flash guide](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/flash/README.md)
- [Plugin layer source](https://github.com/Fire18Parrot/Walksnail-Open/tree/main/plugin-layer)
- [QEMU machine](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/tools/qemu/artosyn.c)

## Safety

The **SD-kit plugin install** only uses the writable `userapp` JFFS2 partition
and leaves the boot chain intact. The **full image** path also replaces the
`userapp`, the kernel, and `uboot0` with raw partition writes; those are
documented with the stock recovery image and a readback check. A bad QSPI write
can still leave the goggles unbootable, and a bad `uboot0` write is the riskiest
step.

## Community and contact

Questions, results from your own goggles, or want to help? Join the
[Discord](https://discord.gg/EjU3ak7sn) or email
[cynyxaerospace@gmail.com](mailto:cynyxaerospace@gmail.com).

Walksnail-Open is free and stays free. If it saved you some time and you'd
like to say thanks, there's a [Ko-fi](https://ko-fi.com/cynyxaerospace);
1 € is plenty.
