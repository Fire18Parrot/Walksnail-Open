# Walksnail-Open one-time image flash guide (`userapp` + kernel + U-Boot)

Target: **Walksnail Avatar HD Goggles V1 / Fat Shark Dominator HD**, firmware
`Avatar_Gnd_39.44.18.img` only.

## Prerequisite: this guide is stage 3–4 only

A stock 39.44.18 goggles has an unknown Linux root password, an unknown U-Boot
console token, and an OTA verifier that rejects unsigned images. **You cannot
start here.** The full chain is:

1. **Signed alpha 20.22.4 first.** Rename the official `Avatar_Gnd_20.22.4.img`
   to a higher filename version (e.g. `Avatar_Gnd_99.99.99.img`) and run the
   goggles' normal SD update. That gives **root / `artosyn`** and the U-Boot
   console **`welcome2anddy`**.
2. **Official 39.44.18 OTA.** Run it from the alpha system. It rewrites the GPT
   to the 39 layout and ships no kernel, so the alpha kernel survives and root
   stays `artosyn`. It also replaces `uboot0` with the 39 build, so the console
   is locked again.
3. From the Linux root shell, write the patched U-Boot (safe: `uboot0` is not
   mounted) with `flash/write-mtd.sh uboot0`.
4. Power-cycle to the patched U-Boot and run the `qspi update` commands below
   for the userapp and the patched kernel.

`userapp0` is the live slot (`part_info` bit 11, mounted at `/local`); write it
from U-Boot, never from the running Linux system. The full step-by-step guide
is [`../docs/install-uart.md`](../docs/install-uart.md).

See [`recovery.md`](recovery.md) for the official UART+USB `u`-key recovery
procedure and the USB-only temporary boot.

> **Status and risk:** the images and JFFS2 round trips have been checked on the
> host and the alpha→39 chain is confirmed on hardware. A bad QSPI write can
> still leave the goggles unbootable. Keep the stock recovery image and UART
> adapter available. Do not use these offsets on Goggles X, Lite, Mini, SE, Sky,
> or another firmware release.

## What is installed

`work/userapp0_walksnail-open_full.img` is a 13 MiB, `0xff`-padded JFFS2 image made
from the stock V1 `userapp0` tree plus the Walksnail-Open plugin layer. It preserves
the stock startup path and adds `/local/plugins/pluginctl` near the end of
`/local/shell/run.sh`.

- Size: `13631488` bytes = `0xD00000`
- SHA-256: `3679668a2dc0b3224bc45ce2e1959ba4af24885293fe97e5915d03a8e179cf0d`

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

### Kernel

The 39.44.18 OTA contains no kernel, so the alpha kernel survives step 2 and
keeps root at `artosyn`. The optional newer kernel is the patched `gnd2426`
image, written in the U-Boot step below:

- `work/gnd39/kernel_artosyn.img` → `kernel.img` on the SD card
- size `8075136` bytes (`0x7B3780`), SHA-256
  `9cb42d14b8cf36fad1b7e3179f287655f713779b2c82ed674843cbbc877cbff7`
- root hash `$1$GwSWKfha$iuZRv1S/PQxIoIPNgFT68/` = `artosyn`
- uImage CRCs recomputed and the decoded initramfs verified

The stock `gnd2426` image has an unknown root hash; see
`analysis/old-firmware-root.md` for the patch details and
`tools/patch-kernel-root.py` to reproduce it.

## Why both `userapp0` and `userapp1`

The initramfs `rcS` selects the live userapp slot from U-Boot's `part_info`
bootarg. On a V1 `part_info=27479` (0x6B57), bit 11 is set, so **`userapp0` is
live and is mounted at `/local`**; `userapp1` is not used. That is why
`userapp0` must be written from U-Boot, never from the running Linux system.
Write the same image to both slots so either boot choice starts Walksnail-Open.
This operation does **not** modify the GPT, DTB, OP-TEE, or RTOS partitions.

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
3. Physical access to the goggles' **3-pin UART0 pads** (the internal header
   used by the official recovery). Verify ground and signal levels before
   connecting; do not infer a pinout from a photograph.
4. A microSD card with a FAT partition readable by U-Boot. Put the image files in
   the root of that partition.
5. A copy of the original `Avatar_Gnd_39.44.18.img` and the stock recovery image.

## Stage the SD card on the host

From the repository root:

```sh
sha256sum -c flash/SHA256SUMS
./flash/stage-sd.sh /path/to/mounted/sdcard
```

The helper copies the install image, recovery image, patched U-Boot, patched
kernel, `write-mtd.sh`, checksums, and command notes. It only copies files; it
never writes a raw device.

## Write the patched U-Boot from Linux

After step 2 (the official 39.44.18 OTA) the 39 build has replaced `uboot0`, so
the console token is unknown again. `uboot0` is not mounted, so it is safe to
write from the Linux root shell (`root` / `artosyn`):

```sh
cd /record
sha256sum uboot0.img
sh write-mtd.sh uboot0 uboot0.img
```

If the card is mounted at `/media/mmcblk0p1` instead, `cd` there; the script
writes its backup next to the image.

`uboot0.img` is `work/uboot0_v1_welcome2anddy.img` (498048 bytes, SHA-256
`58c07b1ed04a625a9d3ec0b2d66170fb80b7a6823e4ced9a8ec258c6d7c41eef`). The
script backs up the current partition to `/record`, erases, writes, and verifies
the readback. Do **not** reboot after a mismatch; restore the backup it prints.

Power-cycle, then enter the restored U-Boot console with
**`welcome2anddy`**.

## Enter U-Boot

1. Insert the SD card and connect the UART adapter (ground, target TX to adapter
   RX, target RX to adapter TX).
2. Open the serial terminal and power on the goggles.
3. The V1 environment has `bootdelay=1`. Repeatedly press **Enter** during
   power-on to stop autoboot, then enter the U-Boot password
   **`welcome2anddy`**. If Linux starts, reset and try again.
4. At the U-Boot prompt, identify the SD device rather than assuming its number:

```text
mmc list
mmc dev 0
mmc part
fatls mmc 0:1
```

If device `0` is not the SD card or partition `1` is not the FAT partition,
replace `0:1` below with the values shown by `mmc list` / `mmc part`.

If `qspi probe 50000000 slow 4b` fails, try `qspi probe 100000000 slow 4b`; the
39.44.18 U-Boot's default `bootcmd` uses 100 MHz.

## Flash Walksnail-Open

Run these commands one at a time and inspect every result:

```text
qspi probe 50000000 slow 4b
mmc dev 0
fatload mmc 0:1 0x82000000 walksnail-open-userapp.img
qspi update 0x82000000 0x1060000 0xD00000
fatload mmc 0:1 0x82000000 walksnail-open-userapp.img
qspi update 0x82000000 0x1D60000 0xD00000
fatload mmc 0:1 0x82000000 kernel.img
qspi update 0x82000000 0x840000 0x7B3780
reset
```

`qspi update` erases, writes, reads back, and compares the data. Do not continue
after a probe, load, erase, write, or verification error. Capture the complete
UART log if anything fails.

The kernel write length is the exact image size, `0x7B3780` (8075136 bytes), not
the full 8 MiB partition. The userapp writes use the full partition size,
`0xD00000`, on purpose (JFFS2 stale-node behaviour).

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
signature. Walksnail-Open does not have Walksnail's private signing key, so a repacked
full OTA is not expected to pass the stock updater. The raw routes write the
`userapp` partitions and the kernel, and the patched `uboot0` is written from
Linux; the signed alpha and 39.44.18 OTAs are still the only OTA files used.
