# OpenSnail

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
- One-time flash procedure documented in `flash/README.md`.

## Install (quick start)

The step-by-step guide is [`docs/install.md`](docs/install.md).

**On a stock unit you must root it first.** The chain is: signed alpha 20.22.4
(renamed to a higher filename version) → official 39.44.18 OTA → patched U-Boot
→ OpenSnail `userapp` + kernel. The alpha flash is the only way to get the known
root (`artosyn`) and U-Boot (`welcome2anddy`) credentials. See the guide for the
full sequence and offsets.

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

## Repository scope

This repository contains the reverse-engineering notes, host-side tooling, the
plugin layer and the flash/SD-boot procedures. Vendor firmware images, extracted
firmware trees and built artifacts are **not redistributed**; they stay in the
local `work/` and `extracted/` directories. The analysis documents name the
exact files, offsets and symbols so results can be reproduced from a legally
obtained firmware image.

## Build the base image

The base image is the stock V1 `userapp` JFFS2 tree plus the plugin layer:

```sh
mkfs.jffs2 -r work/fs/userapp -o work/userapp0_opensnail.img \
  -e 0x10000 -s 0x1000 -m priority -x lzo -U -f
```

The shipped image is padded to the full partition size with `0xff`; see
`flash/README.md` for the exact file, hashes and U-Boot write commands.

## Safety

Verified boot is left intact. Only the `userapp0`/`userapp1` JFFS2 partitions
are written, from U-Boot, with the stock recovery image available.
