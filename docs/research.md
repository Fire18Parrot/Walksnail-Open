---
layout: page
title: Research notes
---

The full notes live in
[`analysis/`](https://github.com/Fire18Parrot/Walksnail-Open/tree/main/analysis).
Each document separates confirmed facts from inference and speculation.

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

## Baseband and RF

| Document | Contents |
|---|---|
| [baseband-rtos.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/baseband-rtos.md) | `boot_assist`, `a7_rtos` loading, CEVA staging |
| [baseband-interface.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/baseband-interface.md) | `/dev/baseband` ioctls, ICC shared memory, mailbox |
| [baseband-cli.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/baseband-cli.md) | RTOS CLI commands, RF/BB register access |
| [rf-signal-chain.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/rf-signal-chain.md) | RF8003 SPI pair and baseband register space |
| [rf-reassessment.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/rf-reassessment.md) | PHY capabilities and compatibility with other FPV systems |

## Userspace, video and plugins

| Document | Contents |
|---|---|
| [userspace-inventory.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/userspace-inventory.md) | Binaries, libraries and services |
| [userspace-video.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/userspace-video.md) | Video/display/UI pipeline and device nodes |
| [plugin-video-api.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/plugin-video-api.md) | Callable video surface: D-Bus, mcam, TCP 6222, recording, overlay |
| [exploit-surface.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/exploit-surface.md) | Boot-time parsing of removable media and the MP4/FFmpeg vector |
| [device-bootlog.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/device-bootlog.md) | Captured stock boot log and mtd layout |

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
