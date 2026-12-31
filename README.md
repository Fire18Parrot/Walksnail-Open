<p align="center">
  <img src="docs/images/logo/walksnail-open-logo.svg" alt="Walksnail-Open logo" width="128" height="128">
</p>

<h1 align="center">Walksnail-Open</h1>

<p align="center">
  <a href="https://fire18parrot.github.io/Walksnail-Open/">Website</a> ·
  <a href="https://discord.gg/EjU3ak7sn">Discord</a> ·
  <a href="mailto:cynyxaerospace@gmail.com">cynyxaerospace@gmail.com</a>
</p>

Reverse engineering and open firmware work for the **Walksnail Avatar HD
Goggles V1** (Fat Shark Dominator HD), which uses the Artosyn AR9201 SoC.

Goal: understand the firmware and extend it with plugins, without closing off the
stock features. The plugin layer and an on-screen menu also run on the **Goggles X**.

## What you get

- **Mod menu** on the goggles' screen: hold BACK ([guide](docs/modmenu.md))
- **Web menu** in your browser over USB ([guide](docs/webui.md))
- **Avatar 39.44.27 for the V1**, which Caddx didn't release for these goggles
  ([release](https://github.com/Fire18Parrot/Walksnail-Open/releases/tag/images-39.44.27-v1))
- **Plugins**: Doom ([guide](docs/doom.md)), Wi-Fi through a USB adapter with a live
  screen mirror ([guide](docs/wifi.md)), a soft greyscale analog picture
  ([guide](docs/analog.md)), or [write your own](docs/plugin-api.md)
- **Goggles X** support, contributed by @pablormago ([guide](docs/goggles-x.md))

**What works on which goggles: [`docs/status.md`](docs/status.md).**

## Install (quick start)

The V1 installs over its internal micro-USB port, with no soldering and no alpha
firmware. From a Linux PC:

```sh
python3 tools/goggles-usb-root.py check     # read-only test
python3 tools/goggles-flash.py plugins      # mod menu, web menu and plugins
```

Then switch the goggles off and on once, and hold **BACK** to open the menu. The
[install guide](docs/install.md) also covers the optional 39.44.27 firmware. It has
been run on an already rooted V1; reports from never-rooted ones are welcome.

The older [UART install](docs/install-uart.md) (alpha 20.22.4 → 39.44.18 → patched
U-Boot and kernel) remains as the fallback and for recovery.

![On-screen mod menu](docs/images/modmenu.png)

## Layout

```text
analysis/        reverse-engineering notes and inventories
flash/           U-Boot flash procedure, staging helper, checksums
plugin-layer/    source of the /local/plugins layer installed on the goggles
research/        experiment code, USB-adapter SDR scripts and small results behind the analog notes (captures: release asset)
tools/           host-side RE helpers, OTA/DTB tools, and the -M artosyn QEMU machine
work/            extracted firmware, decompressed trees, built images, QEMU (local only)
extracted/       original vendor firmware packages and unpacked UI assets (local only)
```

## Research

Boot chain, baseband, radio, video and update format notes are in
[`analysis/`](analysis/README.md). They are dated working notes, and some conclusions were
later overturned; the index says which. A separate track covers the Walksnail 1S VTX V2:
its [debug UART pads](docs/hardware.md) and [access notes](analysis/vtx-root.md).

## Host tooling

| Tool | Purpose |
|---|---|
| `tools/goggles-usb-root.py` | root over the internal USB port: check, enroll an SSH key, persist, remove |
| `tools/goggles-flash.py` | install the plugins; download and stage the 39.44.27 update |
| `tools/build-v1-backport.sh` | build the 39.44.27 image for the V1 |
| `tools/otra_extract.py` | parse OTRA v4 firmware and extract partitions (liblzo2) |
| `tools/ota_patch.py` | inspect/patch OTRA headers and version fields; warns when the signed region changes |
| `tools/firmware_inventory.py` | hash/compare partitions across firmware images (liblzo2) |
| `tools/dtb_dump.py` | dump a flattened device tree (pylibfdt) |
| `tools/patch-kernel-root.py` | patch the root hash in an Artosyn uImage kernel, recompute CRCs, verify the initramfs |
| `tools/mk-userapp-jffs2.sh` | build the padded `userapp` JFFS2 image |
| `tools/mk-custom-initramfs.sh`, `tools/mk-39-initramfs.sh` | build SD-boot initramfs images |
| `tools/plugin-test.sh` | host-side lifecycle test for the plugin layer |
| `tools/qemu/artosyn.c` + `artosyn-machine.patch` | the minimal AR9201 `-M artosyn` system machine |
| `tools/qemu/firmware-test.sh` | QEMU harness: user mode, UI, and kernel bring-up |
| `tools/analog/` | on-goggles analog probes and the live preview (`avlive`) |

## Repository scope

This repository contains the reverse-engineering notes, host-side tooling, the
plugin layer and the flash/SD-boot procedures. Official vendor OTAs and
extracted vendor trees are **not committed**; they stay in the local `work/` and
`extracted/` directories. The analysis documents name the exact files, offsets
and symbols so results can be reproduced from a legally obtained firmware
image. The Walksnail-Open-built images are published as **GitHub Release assets**
(`images-39.44.27-v1` and `images-39.44.18`), not in the git tree; the analog research captures are the
`research-data-2026-12` release asset; `tools/build-userapp-image.sh` and
[`docs/prebuilt.md`](docs/prebuilt.md) reproduce them from an official OTA.

## Build the 39.44.18 image

The base image is the stock V1 `userapp` JFFS2 tree plus the plugin layer. The
reproducible build starts from the official OTA:

```sh
# needs jefferson + mkfs.jffs2 (see docs/prebuilt.md)
tools/build-userapp-image.sh Avatar_Gnd_39.44.18.img work/userapp0_walksnail-open_full.img
```

That extracts the stock tree, overlays `plugin-layer/overlay/plugins`, inserts
the `pluginctl boot` hook into `shell/run.sh`, and pads to `0xD00000`. The
patched kernel and U-Boot are built with `tools/patch-kernel-root.py` and
`tools/patch_uboot_password.py`; full commands and hashes are in
[`docs/prebuilt.md`](docs/prebuilt.md). Prebuilt assets are in the
[release](https://github.com/Fire18Parrot/Walksnail-Open/releases/tag/images-39.44.18).
For 39.44.27, use `tools/build-v1-backport.sh`; see
[`analysis/v1-backport-39.44.27.md`](analysis/v1-backport-39.44.27.md).

## Safety

- Installing the plugins adds files under `/local` and edits its start-up script; no
  firmware is flashed.
- The 39.44.27 update writes the spare system slot (U-Boot included), the UI and the
  radio firmware. A bad U-Boot write is the riskiest: it can leave the goggles
  unable to start.
- The web menu has no password. Keep it on the USB link or a network you trust.

## Community and contact

- Discord: <https://discord.gg/EjU3ak7sn>
- Email: [cynyxaerospace@gmail.com](mailto:cynyxaerospace@gmail.com)

Walksnail-Open is free and stays free. If it saved you some time and you'd
like to say thanks, there's a [Ko-fi](https://ko-fi.com/cynyxaerospace);
1 € is plenty.
