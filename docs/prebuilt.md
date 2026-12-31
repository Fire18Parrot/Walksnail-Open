---
layout: page
title: Prebuilt images
---

Images are published as **GitHub Release assets**, not in the git tree, because they are
large and contain vendor-derived code. There are two sets for the V1:

| Release | Use it for |
|---|---|
| **[39.44.27](https://github.com/Fire18Parrot/Walksnail-Open/releases/tag/images-39.44.27-v1)** | The normal [install](install.html), over the SD card. Also has the raw files and a 39.44.18 rollback image. |
| [39.44.18](https://github.com/Fire18Parrot/Walksnail-Open/releases/tag/images-39.44.18) | The [UART install](install-uart.html): older userapp, patched kernel and patched U-Boot |

Hashes for the 39.44.27 files are in its `SHA256SUMS`. To build that image, use
`tools/build-v1-backport.sh`; see the
[build notes](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/v1-backport-39.44.27.md).
The rest of this page is about the 39.44.18 set.

## What is in the 39.44.18 release

| Asset | Size | SHA-256 | Written to |
|---|---:|---|---|
| `walksnail-open-userapp-39.44.18.img` | `13631488` (`0xD00000`) | `3679668a…179cf0d` | `userapp0` `0x1060000`, `userapp1` `0x1D60000` |
| `kernel-gnd2426-artosyn.img` | `8075136` (`0x7B3780`) | `9cb42d14…cbff7` | `kernel` `0x840000` |
| `uboot0-v1-welcome2anddy.img` | `498048` (`0x79980`) | `58c07b1e…c41eef` | `uboot0` `0x740000` |
| `stock-userapp-recovery.img` | `13631488` (`0xD00000`) | `5fc91cf1…87147c` | both userapp slots (recovery) |
| `write-mtd.sh` | — | `adddfcb6…b7c164c` | SD card root |

Full hashes are in `SHA256SUMS.txt` inside the release (or `dist/SHA256SUMS.txt`
in a local build).

> On the UART route these images do **not** replace the alpha 20.22.4 and official
> 39.44.18 OTAs. A stock unit needs the signed alpha flash first to get root /
> `artosyn` and U-Boot / `welcome2anddy`. Follow
> [UART install](install-uart.html) in order.

> The 39.44.18 userapp has an older key shim. After installing it, run
> `python3 tools/goggles-flash.py plugins` and switch the goggles off and on once.

## Build the userapp image yourself

This is the exact host-side build. It starts from an official
`Avatar_Gnd_39.44.18.img`, so it does not redistribute the vendor tree.

### Requirements

- Python 3 and `tools/otra_extract.py` (uses `liblzo2`).
- `jefferson` for JFFS2 extraction (`pip install jefferson`).
- `mkfs.jffs2` from `mtd-utils`.
- The repo's plugin layer (`plugin-layer/overlay/plugins`).

The repo's own development environment already has these under `work/venv` and
`work/tools`; override the paths if yours are elsewhere:

```sh
export JEFFERSON=/path/to/jefferson
export MKFS_JFFS2=/path/to/mkfs.jffs2
```

### One command

```sh
tools/build-userapp-image.sh Avatar_Gnd_39.44.18.img work/userapp0_walksnail-open_full.img
```

The script:

1. extracts `userapp0.img` from the OTA with `tools/otra_extract.py`;
2. extracts the JFFS2 tree with `jefferson`;
3. overlays `plugin-layer/overlay/plugins`;
4. adds `/local/plugins` to `PATH` and inserts the `pluginctl boot` hook before
   the main `exit` in `shell/run.sh`;
5. builds a 13 MiB JFFS2 with `tools/mk-userapp-jffs2.sh` (64 KiB erase blocks,
   squashed uids, padded to `0xD00000`).

The result is functionally the release image. The SHA-256 may differ because
JFFS2 stores file timestamps; the release image is the known-good build.

### Manual equivalent

```sh
python3 tools/otra_extract.py Avatar_Gnd_39.44.18.img work/gnd_extracted
mkdir -p work/build-userapp
jefferson work/gnd_extracted/userapp0.img -d work/build-userapp/tree
cp -a plugin-layer/overlay/plugins/. work/build-userapp/tree/plugins/

# Insert before the main exit in work/build-userapp/tree/shell/run.sh:
#   if [ -x /local/plugins/pluginctl ]; then
#       /local/plugins/pluginctl boot "$BOARD_VER" "$HW_VER"
#   fi

tools/mk-userapp-jffs2.sh work/build-userapp/tree work/userapp0_walksnail-open_full.img
```

## Build the patched kernel

The kernel patch replaces the md5crypt root hash in the uImage initramfs with
the known `artosyn` hash and recomputes both uImage CRCs.

```sh
python3 tools/patch-kernel-root.py work/gnd2426_extracted/kernel.img work/gnd39/kernel_artosyn.img
python3 tools/patch-kernel-root.py --verify-only work/gnd39/kernel_artosyn.img
```

Expected output hash:
`9cb42d14b8cf36fad1b7e3179f287655f713779b2c82ed674843cbbc877cbff7`.

`work/gnd2426_extracted/kernel.img` is the V1 `gnd2426` ground kernel from your
own dump. If you do not have it, the official **23.23.4** OTA also ships a
kernel with the same unknown `$1$ShTcuFXK$…` hash; it is older but patchable the
same way:

```sh
python3 tools/otra_extract.py Avatar_Gnd_23.23.4.img work/old_extracted
python3 tools/patch-kernel-root.py work/old_extracted/kernel.img work/gnd39/kernel_artosyn.img
```

That produces a different (older) kernel hash. The release uses the `gnd2426`
kernel.

## Build the patched U-Boot

The V1 39.44.18 U-Boot compares `MD5(input)` to a 16-byte literal. The tool
replaces that literal with `MD5("welcome2anddy")` and fixes the non-secure
image checksum.

```sh
python3 tools/otra_extract.py Avatar_Gnd_39.44.18.img work/gnd_extracted
python3 tools/patch_uboot_password.py work/gnd_extracted/uboot0.img \
    welcome2anddy work/uboot0_v1_welcome2anddy.img --scheme md5
```

Expected output hash:
`58c07b1ed04a625a9d3ec0b2d66170fb80b7a6823e4ced9a8ec258c6d7c41eef`.

## Build the stock recovery image

The stock recovery image is the unmodified 39.44.18 `userapp0` JFFS2 padded
with `0xff` to the full partition size, so a raw write cannot leave stale JFFS2
nodes later in the partition.

```sh
python3 - <<'PY'
src = 'work/gnd_extracted/userapp0.img'
out = 'work/userapp0_stock_padded.img'
size = 0xD00000
data = open(src, 'rb').read()
assert len(data) <= size, (len(data), size)
open(out, 'wb').write(data + b'\xff' * (size - len(data)))
print(out, size)
PY
```

Expected hash:
`5fc91cf1b50bde4910f94fa9474c5b3e3a022d25d0b1f5bab312c88bea87147c`.

## Verify everything

```sh
sha256sum work/userapp0_walksnail-open_full.img \
          work/gnd39/kernel_artosyn.img \
          work/uboot0_v1_welcome2anddy.img \
          work/userapp0_stock_padded.img
```

Compare against `flash/SHA256SUMS` (local build) or the release's
`SHA256SUMS.txt`.

## Notes on redistribution

The git repository does **not** contain the official Walksnail OTAs or the
extracted vendor trees. The prebuilt release contains the Walksnail-Open-modified
images for hardware owners; the unmodified stock recovery image is included only
so a failed flash can be reverted. Obtain the official firmware from Walksnail
and follow their terms.
