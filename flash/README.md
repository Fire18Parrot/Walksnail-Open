# OpenSnail one-time `userapp` flash guide

Target: **Walksnail Avatar HD Goggles V1 / Fat Shark Dominator HD**, firmware
`Avatar_Gnd_39.44.18.img` only.

See [`recovery.md`](recovery.md) for the official UART+USB `u`-key recovery
procedure, the unverified U-Boot-prompt install, and USB-only temporary boot.

> **Status and risk:** the images and JFFS2 round trips have been checked on the
> host, but this exact U-Boot sequence has **not yet been run on physical
> goggles**. A bad QSPI write can leave the goggles unbootable. Keep the stock
> recovery image and UART adapter available. Do not use these offsets on Goggles
> X, Lite, Mini, SE, Sky, or another firmware release.

## What is installed

`work/userapp0_opensnail_full.img` is a 13 MiB, `0xff`-padded JFFS2 image made
from the stock V1 `userapp0` tree plus the OpenSnail plugin layer. It preserves
the stock startup path and adds `/local/plugins/pluginctl` near the end of
`/local/shell/run.sh`.

- Size: `13631488` bytes = `0xD00000`
- SHA-256: `5dece79664f4c480556916d849d5acd76441aa48f7760fb3fa816c9906873e23`

Rebuild it from `work/fs/userapp` (stock 39.44.18 tree + plugin layer) with:

```sh
tools/mk-userapp-jffs2.sh
```

The script strips runtime plugin state, builds with 64 KiB erase blocks and
squashed uids, and pads to exactly `0xD00000`. It fails if the tree no longer
fits, rather than emitting a short image.

`work/userapp0_stock_padded.img` is the unmodified stock V1 JFFS2 payload,
padded with `0xff` to the same partition size for recovery.

- Size: `13631488` bytes = `0xD00000`
- SHA-256: `5fc91cf1b50bde4910f94fa9474c5b3e3a022d25d0b1f5bab312c88bea87147c`

The full partition-sized writes are intentional. Writing only the shorter JFFS2
payload can leave old nodes later in the partition, which JFFS2 may merge into
the new filesystem.

### Kernel note (this guide does not write the kernel)

The 39.44.18 OTA contains no kernel, so the goggles keep whichever kernel is
already installed. The current device runs the alpha kernel, whose root
password is the known `artosyn`. If you later install the newer `gnd2426`
kernel, use the patched image:

- `work/gnd39/kernel_artosyn.img`
- size `8075136` bytes, SHA-256
  `9cb42d14b8cf36fad1b7e3179f287655f713779b2c82ed674843cbbc877cbff7`
- root hash `$1$GwSWKfha$iuZRv1S/PQxIoIPNgFT68/` = `artosyn`
- uImage CRCs recomputed and the decoded initramfs verified

The stock `gnd2426` image has an unknown root hash; see
`analysis/old-firmware-root.md` for the patch details and
`tools/patch-kernel-root.py` to reproduce it.

## Why both `userapp0` and `userapp1`

The OTA does not contain the device's live GPT or reveal which slot is active.
The initramfs `rcS` can select either slot using U-Boot's `part_info` bootarg.
Write the same image to both slots so either boot choice starts OpenSnail.
This operation does **not** modify the GPT, kernel, DTB, U-Boot, OP-TEE, or RTOS
partitions.

| Slot | Absolute QSPI offset | Length |
|---|---:|---:|
| `userapp0` | `0x1060000` | `0xD00000` |
| `userapp1` | `0x1D60000` | `0xD00000` |

These are absolute offsets for U-Boot's `qspi update`, not OTA-relative offsets.
They follow from the OTA layout and U-Boot `do_qspi_loadpart` at `0x81c14e80`:
`absolute = 0x110000 + lba_start * block_size`.

## Requirements

1. A USB-to-TTL serial adapter supporting **3.3 V logic** (do not use RS-232
   levels or put 5 V on the target UART).
2. Serial settings: **115200 baud, 8 data bits, no parity, 1 stop bit**, no
   hardware flow control. The console is `ttyS0`.
3. Physical access to the goggles' debug UART. The exact V1 UART pad/header
   identification is **not yet confirmed in this repository**; verify ground and
   signal levels before connecting. Do not infer a pinout from a photograph.
4. A microSD card with a FAT partition readable by U-Boot. Put the image files in
   the root of that partition.
5. A copy of the original `Avatar_Gnd_39.44.18.img` and the stock recovery image.

## Stage the SD card on the host

From the repository root:

```sh
sha256sum -c flash/SHA256SUMS
./flash/stage-sd.sh /path/to/mounted/sdcard
```

The helper copies the install image, recovery image, checksums, and command
notes. It only copies files; it never writes a raw device.

## Enter U-Boot

1. Insert the SD card and connect the UART adapter (ground, target TX to adapter
   RX, target RX to adapter TX).
2. Open the serial terminal and power on the goggles.
3. The V1 environment has `bootdelay=1`. Repeatedly press **Enter** during
   power-on to stop autoboot. If Linux starts, reset and try again.
4. At the U-Boot prompt, identify the SD device rather than assuming its number:

```text
mmc list
mmc dev 0
mmc part
fatls mmc 0:1
```

If device `0` is not the SD card or partition `1` is not the FAT partition,
replace `0:1` below with the values shown by `mmc list` / `mmc part`.

## Flash OpenSnail

Run these commands one at a time and inspect every result:

```text
qspi probe 50000000 slow 4b
mmc dev 0
fatload mmc 0:1 0x82000000 opensnail-userapp.img
qspi update 0x82000000 0x1060000 0xD00000
fatload mmc 0:1 0x82000000 opensnail-userapp.img
qspi update 0x82000000 0x1D60000 0xD00000
reset
```

`qspi update` erases, writes, reads back, and compares the data. Do not continue
after a probe, load, erase, write, or verification error. Capture the complete
UART log if anything fails.

The second `fatload` is deliberate: it reloads known-good data before the second
slot write instead of assuming RAM remained unchanged.

## Post-flash checklist

Allow Linux to boot normally, then check the UART log for `/local` mounting and
stock service startup. At a root shell (serial or SSH when available):

```sh
/local/plugins/pluginctl doctor
/local/plugins/pluginctl list
/local/plugins/pluginctl enable hello
/local/plugins/pluginctl start hello
/local/plugins/pluginctl status hello
/local/plugins/pluginctl logs hello 50
/local/plugins/pluginctl stop hello
```

Two diagnostic plugins ship with the layer:

```sh
/local/plugins/pluginctl install /local/plugins/examples/pipeline-info --enable
/local/plugins/pluginctl start pipeline-info
/local/plugins/pluginctl logs pipeline-info 80

/local/plugins/pluginctl install /local/plugins/examples/lowdelayctl --enable
```

`lowdelayctl` watches `com.artosyn.lowdelay`; its `ctl.sh start`/`stop` can
interrupt the live video pipeline, so leave it in the default watch-only mode
unless you intend to change stream state.

The manifest/environment contract is in `docs/plugin-api.md`; the host-side
lifecycle test is `tools/plugin-test.sh --long`.

The `hello` plugin is only a lifecycle test. It does not touch RF or video
hardware. Also verify normal receiver/video operation before installing other
plugins.

## Recovery: restore stock `userapp`

If the modified JFFS2 image fails to mount or stock services fail, enter U-Boot
again and write the padded stock image to **both** slots:

```text
qspi probe 50000000 slow 4b
mmc dev 0
fatload mmc 0:1 0x82000000 stock-userapp-recovery.img
qspi update 0x82000000 0x1060000 0xD00000
fatload mmc 0:1 0x82000000 stock-userapp-recovery.img
qspi update 0x82000000 0x1D60000 0xD00000
reset
```

The recovery image is derived directly from
`work/gnd_extracted/userapp0.img` (stock payload SHA-256
`43ef038c7c5ab29173cb2dad6ff5542171c072a7331ddfa7c67ab211a299a0d1`).
No stock OTA RSA private key is needed for this direct U-Boot partition write.

## Why not repack the full OTA?

The normal `artosyn_upgrade` / `libar_flash.so` path checks the OTA SHA-256/RSA
signature. OpenSnail does not have Walksnail's private signing key, so a repacked
full OTA is not expected to pass the stock updater. The U-Boot route writes only
the `userapp` partitions and leaves the verified boot chain untouched.
