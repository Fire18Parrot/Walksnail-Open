---
layout: page
title: Walksnail-Open
---

<p align="center"><img src="images/logo/walksnail-open-logo.svg" alt="Walksnail-Open logo" width="112" height="112"></p>

Walksnail-Open is reverse-engineering and open-firmware work for the **Walksnail
Avatar HD Goggles V1** (Fat Shark Dominator HD), built around the Artosyn
**AR9201** SoC.

It adds an on-screen menu, a web menu and plugins to the stock firmware, and brings
Avatar 39.44.27 to the V1. The plugin layer and an on-screen menu also run on the
[Goggles X](goggles-x.html).

**See [Status](status.html) for what works on which goggles.**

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
layer and the flashing guides. Vendor firmware images and extracted
trees are not redistributed; the notes give the exact offsets and hashes so the
work can be reproduced from a legally obtained image.

## Quick links

- [Install](install.html) — over USB: root, optional 39.44.27 firmware, mod menu
- [UART install](install-uart.html) — the older route through the alpha firmware, and recovery
- [Status](status.html) — what works, on which goggles
- [Prebuilt images](prebuilt.html) — downloads, hashes and how to build them
- [Research notes](research.html) — bootchain, baseband, RF, userspace, OTA
- [Plugin API](plugin-api.html) — manifest, lifecycle, CLI, video integration
- [Mod menu](modmenu.html) — hold BACK for an on-screen menu; plugins, files, script runner
- [Web mod menu](webui.html) — browser UI over USB; plugins, files, script runner
- [Wi-Fi mod](wifi.html) — USB Wi-Fi adapter: join your network, SSH, live screen mirror (experimental)
- [Doom](doom.html) — with the glass keys
- [Analog](analog.html) — low-resolution analog picture from the receiver gain loop
- [Flash guide](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/flash/README.md)
- [Plugin layer source](https://github.com/Fire18Parrot/Walksnail-Open/tree/main/plugin-layer)
- [QEMU machine](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/tools/qemu/artosyn.c)

## Safety

Installing the plugins adds files under `/local` and edits its start-up script; no
firmware is flashed. The optional 39.44.27 update writes the spare system slot, the UI and the radio firmware.
Raw writes over UART are for recovery and are the riskiest: a bad U-Boot write leaves
the goggles unable to start.

## Community and contact

Questions, results from your own goggles, or want to help? Join the
[Discord](https://discord.gg/EjU3ak7sn) or email
[cynyxaerospace@gmail.com](mailto:cynyxaerospace@gmail.com).

Walksnail-Open is free and stays free. If it saved you some time and you'd
like to say thanks, there's a [Ko-fi](https://ko-fi.com/cynyxaerospace);
1 € is plenty.
