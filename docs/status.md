---
layout: page
title: Status
---

What works, on which goggles, and how we know. This page is the reference: if another
page disagrees with it, this one is right. Last checked: **31 December 2026**.

"Works" means someone ran it on real goggles.

## Goggles V1 (Fat Shark Dominator HD)

| Feature | Status | Notes |
|---|---|---|
| [Root over USB](install.html#2-check-that-usb-root-works) | Works | On an already rooted V1 with 39.44.27. **Not yet confirmed on a V1 that was never rooted.** |
| [39.44.27 firmware](install.html#3-update-the-firmware-optional) | Works | Release v4 flashed over SD on 31 December 2026. Head tracking does not work. Copying the image over USB with `push-ota` is untested; use `stage`. |
| [Mod menu](modmenu.html) | Works | |
| [Web menu](webui.html) | Works | |
| Key shim (stock menu ignores keys while the mod menu is open) | Works | In the 39.44.27 image since v4 |
| [Wi-Fi adapter](wifi.html) | Works, experimental | On the developers' units, with the adapters listed there |
| Screen mirror in a browser | Works, experimental | Part of the Wi-Fi plugin |
| [Analog picture](analog.html) | Works on the bench | Greyscale and very soft; not for flying. Starts and stops from the mod menu. |
| Patched U-Boot and kernel | Works | Known console and root passwords |
| [UART install](install-uart.html) | Works | The older route, through the alpha firmware |

## Goggles X

| Feature | Status | Notes |
|---|---|---|
| Root over USB | Works | On a stock X with 39.44.18 |
| [Plugin layer and on-screen menu](goggles-x.html) | Works | 39.44.18. Installing the kit from an SD card is untested. |
| Modified firmware images | None | The V1 images are **not** for the X |

## Plugins

| Plugin | Status |
|---|---|
| `modmenu`, `webui` | Work on the V1 |
| [`doom`](doom.html) | Fully tested on the V1; not tested on the X |
| `usbwifi` | Works, experimental |
| `analog` | Works on the V1, including start and stop from the mod menu |
| `iqprobe` | Research tool. Its register sweep has run on a V1. |
| `hello`, `pipeline-info`, `lowdelayctl`, `syswatch`, `recordwatch`, `bootreport` | Examples; no goggles test on record |

## Not possible or not done

- **Raw radio samples (I/Q) on the V1:** every software route we found was tested and
  closed. See the [summary](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/analog-iq-research.md).
- **Head tracking on V1 39.44.27:** needs a kernel driver the V1 kernel lacks.
- **OpenIPC and RubyFPV through a USB adapter:** planned, not working yet.

Tested something that's listed as unconfirmed? Tell us on the
[Discord](https://discord.gg/EjU3ak7sn), with your goggles model and firmware version.
