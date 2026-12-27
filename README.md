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

Goal: understand the whole firmware first, then add features through a stable
base image that is flashed once and extended with sideloaded plugins. Analog
FPV reception is one possible feature, not the only one.

## Current state

- Firmware `Avatar_Gnd_39.44.18.img` parsed (OTRA v4) and all partitions
  extracted to `work/gnd_extracted`.
- Boot chain mapped end to end (`analysis/bootchain.md`).
- Baseband RTOS loading understood (`analysis/baseband-rtos.md`): `boot_assist`
  loads the `a7_rtos` image with an OTRA magic check and a byte-sum checksum,
  then starts CPU 3. No RSA/signature check in that userspace loader.
- RTOS baseband CLI mapped (`analysis/baseband-cli.md`) with RF/BB register
  access commands and a full name/symbol table.
- Userspace and modules inventoried (`analysis/userspace-inventory.md`).
- Plugin layer implemented under `plugin-layer/` and installed into the
  extracted `userapp` tree; a full partition-sized JFFS2 image has been built
  and round-tripped.
- Standalone on-screen mod menu (`modmenu` plugin): hold BACK to draw a
  plugin/file/script menu over the live UI. Keys are sniffed from
  `fpv_grd_service`'s loopback UDP packets; the ADC and stock UI are untouched.
  See [`docs/modmenu.md`](docs/modmenu.md).
- Browser mod menu (`webui` plugin) over the USB/RNDIS link; see
  [`docs/webui.md`](docs/webui.md).
- `keyshim` preload: while the mod menu or a game is open, key presses no longer
  reach the stock `GlassesUI` (active after one reboot); see
  [`plugin-layer/overlay/plugins/keyshim/README.md`](plugin-layer/overlay/plugins/keyshim/README.md).
- **Avatar HD Goggles X** (contributed by @pablormago): the plugin runtime and
  an on-screen menu run on a rooted stock X (39.44.18). The menu (`gxmenu`) is a
  normal Qt QWS client window of the stock UI, and an installer kit changes
  one line of `run.sh` (with backup and verify-or-restore). Nothing is flashed.
  See [`docs/goggles-x.md`](docs/goggles-x.md) and
  [`plugin-layer/goggles-x`](plugin-layer/goggles-x/README.md).
- `keyshim` fix: the ARM `getpeername` syscall number was wrong (368 instead
  of 287), so keys sent with a connected `send()` were not grabbed. It's fixed
  in the source and in the V1 SD kit (`flash/modmenu-sd/plugins.tar.gz`). The
  flashable userapp images in the releases still have the old build.
- `doom` plugin: Doom on the goggles' screen with the glass keys (bring your own
  WAD); see [`plugin-layer/overlay/plugins/examples/doom/README.md`](plugin-layer/overlay/plugins/examples/doom/README.md).
- Wi-Fi mod (`usbwifi` plugin, experimental): a Realtek USB Wi-Fi adapter on the
  internal micro-USB (OTG) port joins your network through a captive-portal setup, with SSH and a
  live screen mirror at `:8088`; see [`docs/wifi.md`](docs/wifi.md).
- One-time flash procedure documented in `flash/README.md`.

## Recent discoveries

Ongoing research into the **Walksnail 1S VTX V2** (same AR9201 SoC, the air
unit rather than the goggles) has turned up:

- **Debug UART pads on the VTX board** give a real console to both U-Boot and
  the Linux login prompt (`ttyS0`) — separate from the MSP/OSD UART
  `fpv_sky_service` uses on the FPV link. Pinout and wiring:
  [`docs/hardware.md`](docs/hardware.md).
- **The U-Boot console password check is the same mechanism and the same
  stored digest across firmware generations** — raw, unsalted MD5 of the
  typed command line, confirmed independently on both the V1 goggles' and the
  VTX's own U-Boot builds (`83c8629b28f36b88e970c2952c174949`). Live-verified
  against the actual running code (not just static analysis) using the local
  QEMU machine below. Details: [`analysis/uboot-password.md`](analysis/uboot-password.md).
- **The local `-M artosyn` QEMU machine now boots raw firmware, not just
  Linux kernels.** A one-line change lets U-Boot itself run under QEMU via the
  generic loader, fully interactively, reproducing real-hardware behavior
  byte-for-byte — a safe way to test password/console hypotheses without
  touching physical hardware. The VTX's own kernel also boots under QEMU
  further than the goggles' kernel did, before hitting a different deadlock
  (a genuine kernel spinlock, not a timing issue). Details:
  [`analysis/qemu.md`](analysis/qemu.md).
- **The VTX's SD/storage-chip password-reset injection path is a hardware
  dead end on units with a broken USB port**: the clean-system upgrade
  scanner (`ar_fpv_upgrade`) only looks at externally-mounted USB storage
  (the VTX acting as USB host), not the VTX's own storage chip (exposed the
  other way around, as a USB gadget). No physical SD slot exists as an
  alternative. Details: [`analysis/vtx-root.md`](analysis/vtx-root.md).
- GPIO bank/port mapping on the AR9201 confirmed from the real DTS: only
  **port A of each GPIO bank is interrupt-capable**; a raw `/dev/mem` register
  write to an interrupt-capable port (e.g. the clean-system button's GPIO39)
  risks hanging the device, while a non-interrupt port (e.g. GPIO137, also
  the status LED) does not. Details: [`analysis/vtx-root.md`](analysis/vtx-root.md).

## Install (quick start)

The step-by-step guide is [`docs/install.md`](docs/install.md). Prebuilt images
are in the [release](https://github.com/Fire18Parrot/Walksnail-Open/releases/tag/images-39.44.18);
the reproducible build is in [`docs/prebuilt.md`](docs/prebuilt.md).

**On a stock unit you must root it first.** The chain is: signed alpha 20.22.4
(renamed to a higher filename version) → official 39.44.18 OTA → patched U-Boot
→ Walksnail-Open `userapp` + kernel. The alpha flash is the only way to get the known
root (`artosyn`) and U-Boot (`welcome2anddy`) credentials. Root lives in the
kernel's built-in initramfs and the U-Boot password in `uboot0`, so neither is
reset by a `userapp` reflash; the guide's
["Where the passwords live"](docs/install.md#where-the-passwords-live-why-they-survive-each-step)
table shows what each step writes. See the guide for the full sequence and offsets.

Once rooted (or after the full image is installed), the plugin-only path is:

1. Copy `flash/modmenu-sd/plugins.tar.gz` and `install-modmenu.sh` to the SD
   card root.
2. On the goggles (SSH or UART): `sh /record/install-modmenu.sh`
3. Verify: `/local/plugins/pluginctl list`
4. Web menu: `http://192.168.3.100:8080/`
5. On-screen menu: hold **BACK** until the long-press opens it.

The plugin install does **not** write flash. The full `userapp` image and SD
boot are optional; see the guide.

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

## Host tooling

| Tool | Purpose |
|---|---|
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
(`images-39.44.18`), not in the git tree; the analog research captures are the
`research-data-2026-12` release asset; `tools/build-userapp-image.sh` and
[`docs/prebuilt.md`](docs/prebuilt.md) reproduce them from an official OTA.

## Build the base image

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

## Safety

Verified boot is left intact. Only the `userapp0`/`userapp1` JFFS2 partitions
are written, from U-Boot, with the stock recovery image available.

## Community and contact

- Discord: <https://discord.gg/EjU3ak7sn>
- Email: [cynyxaerospace@gmail.com](mailto:cynyxaerospace@gmail.com)

Walksnail-Open is free and stays free. If it saved you some time and you'd
like to say thanks, there's a [Ko-fi](https://ko-fi.com/cynyxaerospace);
1 € is plenty.
