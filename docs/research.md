---
layout: page
title: Research notes
---

The full notes live in
[`analysis/`](https://github.com/Fire18Parrot/Walksnail-Open/tree/main/analysis).
Each document separates confirmed facts from inference and speculation. They are dated
working notes: some conclusions were later overturned, and those say so at the top. For what
works today, see [Status](status.html).

## Firmware and boot

| Document | Contents |
|---|---|
| [bootchain.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/bootchain.md) | ROM → SPL → U-Boot → kernel → initramfs; image headers and checksums |
| [firmware-inventory.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/firmware-inventory.md) | Partition offsets, sizes, hashes and variant differences |
| [ota-signature.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/ota-signature.md) | OTRA v4 header and raw-RSA signature verification |
| [ota-patching.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/ota-patching.md) | What can be patched in an update file without breaking the signature |
| [old-firmware-root.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/old-firmware-root.md) | Root hashes per build; patched `gnd2426` kernel |
| [uboot-password.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/uboot-password.md) | U-Boot password checks per firmware generation |
| [sd-boot.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/sd-boot.md) | Booting a custom initramfs from SD without flashing |
| [qemu.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/qemu.md) | `-M artosyn` machine and where the stock kernel stops |
| [alpha-bootlog.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/alpha-bootlog.md) | Annotated UART boot log of the alpha 20.22.4 firmware |
| [password-cracking.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/password-cracking.md) | Archived: hash-cracking campaign, no longer needed |
| [v1-backport-39.44.27.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/v1-backport-39.44.27.md) | How the 39.44.27 image for the V1 is built |
| [goggles-x.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/goggles-x.md) | Goggles X: USB root, hardware, plugin port |
| [vtx-root.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/vtx-root.md) | Root/access notes for the Walksnail 1S VTX V2 |

## Baseband and RF

| Document | Contents |
|---|---|
| [baseband-rtos.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/baseband-rtos.md) | `boot_assist`, `a7_rtos` loading, CEVA staging |
| [baseband-interface.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/baseband-interface.md) | `/dev/baseband` ioctls, ICC shared memory, mailbox |
| [baseband-cli.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/baseband-cli.md) | RTOS CLI commands, RF/BB register access |
| [rf-signal-chain.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/rf-signal-chain.md) | RF8003 SPI pair and baseband register space |
| [rf-reassessment.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/rf-reassessment.md) | PHY capabilities and compatibility with other FPV systems |
| [baseband-symbols.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/baseband-symbols.md) | A7 RTOS baseband symbol map (derived) |
| [receive-path.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/receive-path.md) | V1 baseband receive path: decode and corrections |
| [ar8030-kinship.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/ar8030-kinship.md) | AR9201 vs AR8030: shared baseband IP and what it means for raw I/Q |
| [ar8020-sdk.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/ar8020-sdk.md) | What the public AR8020 SDK tells us |
| [mh1412-artosyn-re-review.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/mh1412-artosyn-re-review.md) | Review of the fpvOS developers' Artosyn RE notes |

## Analog video and the raw-I/Q search

| Document | Contents |
|---|---|
| [analog-iq-research.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/analog-iq-research.md) | **Start here:** summary of the analog and raw-I/Q search, with every closed route |
| [rtos-iq-hunt.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/rtos-iq-hunt.md) | The full log: raw-I/Q tap search, AGC slope detection, frame-timing registers, decoder-buffer analysis, register update rates, every closed route |
| [analog-live-quality.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/analog-live-quality.md) | Live analog operating point and the motion-adaptive blend |
| [ar9201-analog-iq.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/ar9201-analog-iq.md) | AR8030-style receive tap: tried on hardware and ruled out |
| [goggles-session-runbook.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/goggles-session-runbook.md) | Archived runbook; its safety rules still apply |

## Userspace, video and plugins

| Document | Contents |
|---|---|
| [userspace-inventory.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/userspace-inventory.md) | Binaries, libraries and services |
| [userspace-video.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/userspace-video.md) | Video/display/UI pipeline and device nodes |
| [plugin-video-api.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/plugin-video-api.md) | Callable video surface: D-Bus, mcam, TCP 6222, recording, overlay |
| [exploit-surface.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/exploit-surface.md) | Boot-time parsing of removable media and the MP4/FFmpeg vector |
| [device-bootlog.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/device-bootlog.md) | Captured stock boot log and mtd layout |
| [key-input.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/key-input.md) | Key input and the mod-menu trigger |
| [webui.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/webui.md) | Web mod menu internals |
| [usbwifi-driver-abi.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/usbwifi-driver-abi.md) | USB Wi-Fi dongle driver: net_device ABI and wext build |

## Host tooling

| Tool | Purpose |
|---|---|
| `tools/otra_extract.py` | Parse OTRA v4 firmware and extract partitions |
| `tools/firmware_inventory.py` | Hash/compare partitions across images |
| `tools/dtb_dump.py` | Dump a flattened device tree |
| `tools/patch-kernel-root.py` | Patch the kernel root hash, recompute CRCs, verify |
| `tools/mk-userapp-jffs2.sh` | Build the padded `userapp` JFFS2 image |
| `tools/plugin-test.sh` | Host-side plugin lifecycle test |
| `tools/qemu/artosyn.c` | Minimal AR9201 QEMU machine |
| `tools/analog/` | On-goggles probes: live analog preview (`avlive`), register rate/sweep tools (`bbrate`, `eqsweep`, `memsnap`, …) |

## Research code and capture data

[`research/`](https://github.com/Fire18Parrot/Walksnail-Open/tree/main/research) holds the experiment
code and small text results behind the analog notes: RTOS probe payloads, the address-space sweep,
the AGC capture tools, analysis and simulation scripts, and the decoder-buffer parser.
[`research/dongle-sdr/`](https://github.com/Fire18Parrot/Walksnail-Open/tree/main/research/dongle-sdr) is the
PC-side analog reference receiver (a Realtek USB Wi-Fi adapter as a raw-I/Q SDR, on top of
[snokvist/wifi-sdr](https://github.com/snokvist/wifi-sdr)); its I/Q captures of the analog VTX are a second
asset in the same release.

The raw captures (decoder-buffer snapshots on the VTX channel and on an empty channel, AGC captures,
LO sweeps, register logs and plots; about 2 GB unpacked) are a release asset:
[research-data-2026-12](https://github.com/Fire18Parrot/Walksnail-Open/releases/tag/research-data-2026-12).
No vendor firmware or RF chip configuration is included.
