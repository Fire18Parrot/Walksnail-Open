# 39.44.27 backport to the Goggles V1 (board type 0)

Date: 2026-12-20, updated 2026-12-31. Status: **flashed over SD and running on a V1**
(v4 of the release: both U-Boot copies, kernel and RTOS hashes read back, plugin layer
and key shim running). Everything marked [C] was confirmed on files or under QEMU
user-mode emulation. [I] is inferred.

## 1. What Caddx shipped

Release 39.44.27 (walksnail.app, 14 Dec 2026) has goggles images for X, Lite
and VRX (`AvatarSE_Gnd`). It has **no `Avatar_Gnd_*.img`** (V1 / Dominator HD).
The release notes don't mention V1.

| File | SHA-256 | Stock signature |
|---|---|---|
| `AvatarLite_Gnd_39.44.27.img` | `ad6f6ab2bb50bbb8f417de8711b824ebdf0a34c5dfb2676caa3d20fa91a2735e` | OK |
| `AvatarX_Gnd_39.44.27.img` | `847dc654766f1cfad178a328c43f48260080a9e61ac62989c8a23a19730c7905` | OK |

Downloads live only in the gitignored `work/v27/dl/` of the OpenSnail
checkout.

## 2. How V1 support differs, partition by partition

Hashes are of the decompressed payloads.

| Partition | V1 39.44.18 | Lite 39.44.18 | Lite 39.44.27 | Note |
|---|---|---|---|---|
| env0 | `8c3cf78b…` | `1748f4c0…` | `1748f4c0…` | Lite env adds a disabled UART node |
| optee0 | `4e6919dd…` | same | same | identical everywhere |
| uboot0 | `233560f9…` | `bd7a70ff…` | `36b39656…` | Lite U-Boot adds an LT9211 LCD-bridge init |
| dtb0 | `f469716d…` | same | **same** | V1 and Lite share one DTB [C] |
| userapp0 | `43ef038c…` | `74520e3b…` | `d71f763b…` | see below |
| uiapp | `a513bdbf…` | `aac50243…` | `15b8a5a8…` | GlassesUI |
| a7_rtos | `3f3f9b71…` | `d579f1e4…` | `7671adae…` | Lite RTOS = V1 RTOS + LT9211 driver |
| rom/loader | `8811…`/`ecbf…` | | `1a4a…`/`4b56…` | container SPL/ROM differ by product |

Findings:

- **[C] In 39.44.18, V1 and Lite run the same userspace.** `GlassesUI`,
  `ar_fpv_upgrade` and `mergeUserConfig2sdk` are byte-identical apart from
  build timestamps. The product is chosen at runtime by `fpv_type --type`
  (`BOARD_VER` 0 = dual OLED = V1).
- **[C] The 39.44.27 userapp still contains every board-0 branch.**
  `start_fb.sh` is identical to V1 39.44.18 (the `BOARD_VER == 0` paths are
  still there). `fpv_type` and `factory/` are unchanged, and the file set is
  identical. The only script differences vs V1 39.44.18:
  - `run.sh` gains an unconditional I2C block that programs a Lite LCD bias
    PMIC (bus 1, address `0x3e`, VPOS/VNEG 6 V);
  - `screen_test.sh` adds board 5 (new hardware).
- **[C] RTOS:** the Lite 39.44.27 `a7_rtos` keeps every string of the V1
  39.44.18 RTOS and adds about 30 (LT9211 LVDS bridge, `lcd_scan`). No V1 code
  was removed at string level.
- **[C] DDR:** the updater compares the DDR settings in the new image with the
  running ones. V1 39.44.18 and Lite 39.44.27 both report `type 4, 2133 MHz,
  32-bit`; X 39.44.27 reports 2400 MHz. **Lite is the correct donor; X is
  not.**
- **[C] What actually breaks V1: the head-tracker IMU.** 39.44.18
  `GlassesUI` drives the ICM2060x from userspace through
  `/dev/spidev32766.0`. 39.44.27 `GlassesUI` removed that path entirely.
  It opens `/dev/ar_imu` and configures it with
  `ioctl(fd, 0x403C6900, struct[60])` (`GlassesUI` 0x4b234). That is a kernel
  driver (ICM2060x/ICM4060x). It is not in the V1 kernel (alpha 4.9.38, Jul
  2022), not in the RTOS, and not shipped as a module in any 39.44.27 userapp.
  OTAs never update the kernel (`kernel upgrade=0`), so this depends on
  factory kernels of newer units.
  - **Expected V1 effect [I]:** head tracking and gyro calibration don't work.
    Everything else (video, menus, DVR, OSD) is unaffected.
  - Under emulation both UIs start, report `fpv board_type = 0`, and reach
    the same baseband wait loop.
- 39.44.27 `GlassesUI` also gained an MCU protocol on `/dev/ttyS1` (`lx6911`,
  `mcu_set_oled_*`) for new hardware. [I] It is gated by board type; this has
  not been checked on a V1.

So "V1 support dropped" here is mostly a packaging decision (no
`Avatar_Gnd` image) plus the IMU moving to a kernel driver that V1 kernels
don't have. Board gates in the scripts were not removed.

## 3. The SD updater accepts a zero signature (no bypass needed)

**[C] The stock updater accepts any OTRA image whose SHA-256 field is
correct, if the 256-byte RSA signature field is all zeros.**

`libar_flash.so: rsa_verify_image` (V1 kernel initramfs copy
`ee49bf64…`, function at 0x8ce4) does the following:

1. It hashes `image[0x160 : 0x160+img_size]` and compares the result with the
   32-byte hash at 0x40. A mismatch is error 3404. This is the integrity check.
2. It loads `/etc/artosyn_upgrade_public_rsa2048.pem` and computes
   `m = sig^e mod n`. It writes `m` big-endian into a buffer and sets
   `len = mp_unsigned_bin_size(m)`.
3. It compares `len` bytes of `m` with the **last `len` bytes** of the
   digest, then returns `len` (≥ 0 means OK).

For `sig = 0`, `m = 0` and `len = 0`. The compare loop runs zero times, and the
function returns 0, which counts as success. A non-zero forged signature
fails, as it should.

Reproduced under `qemu-arm` with the vendor's own `artosyn_upgrade -v`
binary and libraries:

| Image | V1 kernel `libar_flash` | 39-era `libar_flash` (`2a06c620…`) |
|---|---|---|
| stock `Avatar_Gnd_39.44.18.img` | Verify success | — |
| repack, zero signature | **Verify success** | **Verify success** |
| repack, random signature | signature verify failed | signature verify failed |
| repack, one payload byte flipped | error 3404 (hash) | — |
| `Avatar_Gnd_39.44.27.img` (this backport) | **Verify success** | — |

After verification, the emulated run stops at `Verify ddr setting fail`
because there's no DDR controller to read. That happens before any flash
write.

Consequences:

- Our images ship with a zeroed signature and a correct SHA-256. No updater
  patch, no plugin, no key swap. The SHA-256 check still rejects corrupted
  downloads.
- The bypass is in vendor code, not in Walksnail-Open. [I] Stock units
  probably accept such images too, since the same code is in the 39-era
  library. That makes it a possible root path without the alpha step, but it
  hasn't been tested on a stock unit.
- `img_size` at 0x08 is the **file length minus 0x160**. Getting it wrong
  gives error 3404, because the hash then covers the wrong range.
- `tools/ota_patch.py` / `analysis/ota-patching.md` said a zero signature
  would be rejected. That was an untested inference and is wrong.

### How the SD update runs (why a boot plugin would not have worked)

`fpv_key_upgrade` sets `/local/sirius-clean-system-flag`. On the next boot,
`run.sh` takes the clean-system branch: `start_fb.sh` →
`/etc/init.d/start_clean_system.sh` → `/tmp/ar_fpv_upgrade -r 0` (with
`/local/usr/lib/*` copied to `/tmp` and `LD_LIBRARY_PATH=/tmp:…`), then
`exit 0`. `pluginctl boot` never runs on that boot, and the RAM initramfs is
fresh. A boot-time key or updater swap would have been lost.

## 4. The image set

Built by `tools/build-v1-backport.sh`. The OTRA container
comes from `tools/otra_build.py`.

Recipe:

- **Container:** the V1 39.44.18 OTA (V1 rom/loader, so the DDR check sees
  the V1 SPL settings; V1 env and partition table).
- **userapp0:** Lite 39.44.27 userapp, with these changes:
  - the Lite LCD PMIC block removed from `run.sh`;
  - V1 `start_logo.yuv`;
  - the Walksnail-Open plugin layer (`plugin-layer/overlay/plugins`:
    modmenu, webui, keyshim, analog, doom, usbwifi, iqprobe…). The 2026-12-20
    build used the development copy, whose `analog/start.sh` restarts the
    baseband first and uses the 5928 MHz pin;
  - the `/local/plugins` PATH entry and the `pluginctl boot` hook.

  It is padded to 0xD00000. Symlinks are real (the newer jefferson keeps
  them).
- **uiapp, a7_rtos:** Lite 39.44.27, unchanged (uiapp padded to 0xF00000).
- **env0, optee0, dtb0:** V1 39.44.18, written again (identical to what the
  goggles run after the 39.44.18 install).
- **uboot0:** the **patched V1 U-Boot (`welcome2anddy`)**,
  `uboot0-v1-welcome2anddy.img` (`58c07b1e…c41eef`, same size as the stock
  payload), so the console token survives the update.
- **Upgrade flags are the stock ones** (`env0 optee0 uboot0 dtb0 userapp0
  uiapp a7_rtos` = 1, their `*1` twins = 0).
- **4 KiB trailer:** vendor OTAs end with a 4096-byte block after the last
  segment (inside `img_size` and the SHA-256). `libar_flash` `get_hdr_ext()`
  copies it from `file_end - 4096`: version string at 0x00 (`39.44.18`),
  per-partition A/B flags at 0x80 (`00 00 01 01 01 01 01 01 00 01 01 01 01
  00 00` = env, optee, uboot, dtb, userapp are pairs), `part_status` 2 at
  0x100. `otra_build.py` now copies it from the base image
  (`--trailer-version` sets the string).
- **Why the first two uploads failed with "No upgrade"** (2026-12-20,
  `21ea0fd2…` and `8a5b00bf…`): both lacked the trailer, so `get_hdr_ext`
  read compressed data as the pair flags. UART log of the second attempt:
  file found, zero signature accepted, DDR OK, then `do_upgrade_sanity_check`
  failed with `check partitions valid rule failed / partition: kernel`
  (the garbage marked `kernel` as an A/B pair; the rule wants exactly one
  active partition per pair, every single partition active). `ar_fpv_upgrade`
  shows the same "No upgrade" screen (`ota_bar_failed.bmp`) for any failure.
  qemu-user never reached this check (it runs after MTD init).
- **kernel:** `upgrade=0`, as in every 39.44.x OTA. Root stays `artosyn`.
- **Signature:** zero. SHA-256 is correct.

Outputs (OpenSnail `work/v27/out/`, gitignored):

| File | SHA-256 |
|---|---|
| `Avatar_Gnd_39.44.27.img` (SD update) | `a2b9f37769982111fe930075c31f73643adea8fcdf985d19e433fd875d390c6b` |
| `userapp0_walksnail-open_39.44.27.img` (0xD00000) | `6c1b3b28b319f8232befff7d99198b917a87caa866581fb831a3fe05127d0dbf` |
| `uiapp_39.44.27.img` (0xF00000) | `2f7a4fc7cb9efb5caa9f18c1b3212c9be8f8e2c038adf1a3fce3b1cb25e1c5a7` |
| `a7_rtos_39.44.27.img` (0x600000) | `97deff4ca86338be948ad5c6c629a755e6f1ed123f16d18d636750db852a9ca1` |

These are the v4 files (2026-12-31). v3 (`cb6bd0d0…`, userapp `4df96638…`) was the same
build without the key shim and with the stock boot logo.

Rollback set (`work/v27/rollback/`): the V1 39.44.18 payloads with the
current plugin layer, same recipe.

| File | SHA-256 |
|---|---|
| `Avatar_Gnd_99.44.18.img` (SD) | `72afd3bb1c7ca9f2034a300dbd36dab229ff15d4d0e75659ade8a7db156c452c` |
| `userapp0_walksnail-open_39.44.18.img` | `74928d308c704b555e7290498f4f8f26336109a9150113b364ff34a764c5b3d1` |
| `uiapp_39.44.18.img` | `6c7bc6f420a0e4ac55201d558d7737655f71130832c05ec98bc888942c0241f9` |
| `a7_rtos_39.44.18.img` | `1711a46265828a1872a12c83005615ba597954377049b128e484b62ecb6d1789` |

JFFS2 images embed timestamps, so a rebuild gives different hashes with the
same content.

Rebuild:

```sh
PYTHON=<venv with cryptography> JEFFERSON=<jefferson> MKFS_JFFS2=<mkfs.jffs2> \
  tools/build-v1-backport.sh AvatarLite_Gnd_39.44.27.img Avatar_Gnd_39.44.18.img OUTDIR
```

## 5. Install

Prerequisite: a rooted V1 on Walksnail-Open 39.44.18 (alpha kernel, patched
U-Boot).

### A. SD card (primary)

1. Check the file: `sha256sum Avatar_Gnd_39.44.27.img`.
2. Copy `Avatar_Gnd_39.44.27.img` to the root of the FAT/exFAT SD card. Leave
   no other `Avatar_Gnd_*.img` on it.
3. Update the same way the official 39.44.18 OTA was applied. The goggles
   reboot into clean-system mode, verify and write `userapp0`, `uiapp` and
   `a7_rtos`, then reboot. Do not power off during the write.
4. Check: the version shows 39.44.27; `/local/plugins/pluginctl list` works;
   the web UI is at `http://192.168.3.100:8080/`; hold BACK for the modmenu.

The filename version is the anti-downgrade gate. 39.44.27 > the running
39.44.18 (read from `/etc/sdk.version`, copied from the userapp), so no
renaming is needed.

### B. Patched U-Boot `qspi update` (alternative, needs UART)

Absolute QSPI offsets = OTA flash offset + 0x110000:

```text
# userapp0_walksnail-open_39.44.27.img -> 0x1060000, 0xD00000
# uiapp_39.44.27.img                   -> 0x2A60000, 0xF00000
# a7_rtos_39.44.27.img                 -> 0x3960000, 0x600000
qspi probe 50000000 slow 4b     # or: qspi probe 100000000 slow 4b
fatload mmc 0:1 0x82000000 userapp0_walksnail-open_39.44.27.img
qspi update 0x82000000 0x1060000 0xD00000
fatload mmc 0:1 0x82000000 uiapp_39.44.27.img
qspi update 0x82000000 0x2A60000 0xF00000
fatload mmc 0:1 0x82000000 a7_rtos_39.44.27.img
qspi update 0x82000000 0x3960000 0x600000
reset
```

(Use `mmc list` / `mmc part` if the card is not `0:1`. Load address and probe
follow `flash/README.md`. Stop if any `qspi update` reports a compare error.) Optionally write the same userapp to
`userapp1` (0x1D60000) so both slots match.

## 6. Recovery / rollback

The bootloader, kernel, env and DTB are never touched by this image, so the
patched U-Boot console (`welcome2anddy`) always stays available as a
fallback.

1. **Back to Walksnail-Open 39.44.18 over SD:** copy
   `rollback/Avatar_Gnd_99.44.18.img` and update. The 99 in the filename
   passes the anti-downgrade gate (same trick as the alpha
   `Avatar_Gnd_99.22.4.img`). The payload is 39.44.18, so afterwards
   `/etc/sdk.version` reads 39.44.18 again and later updates work normally.
2. **Over U-Boot:** write the three `rollback/*_39.44.18.img` files with the
   offsets in 5B. Or write the released
   `userapp0_walksnail-open_full.img` / `stock-userapp-recovery.img` to the
   userapp slots, plus the 39.44.18 uiapp/a7_rtos.
3. **To full stock 39.44.18:** rename the signed official
   `Avatar_Gnd_39.44.18.img` to `Avatar_Gnd_99.44.18.img` and update. This
   **re-locks uboot0** (MD5 token). Restore the patched U-Boot afterwards
   with `sh /record/write-mtd.sh uboot0 uboot0.img` (kernel and root are
   unchanged).

## 7. Risks and open items

- Boots on a V1 (2026-12-31). If another unit has trouble:
  - no video/OSD: RTOS or display problem → rollback over SD if the UI comes
    up, otherwise U-Boot;
  - head tracking dead: known (§2).
- RTOS LT9211 init on a board with no LT9211. [I] It is gated by board type
  (Lite 39.44.18 already shipped this RTOS code alongside V1-identical
  userspace), but V1 never ran it.
- `GlassesUI` MCU (`/dev/ttyS1`) code on V1: not checked.
- Head tracking fix (follow-up): an `LD_PRELOAD` shim in `GlassesUI` that
  serves `/dev/ar_imu` (`open`/`ioctl 0x403C6900`/`read`) from the V1
  spidev ICM2060x, or a 4.9.38 `ar_imu` module. This needs the `read()`
  record format reversed from `GlassesUI` 0x4b234ff.
- Side finding: the older jefferson used for the 39.44.18 release
  (`work/build-userapp/tree`, `work/fs/userapp`, `work/qemu/v1root`) turned
  symlinks into 14-byte text files (`libz.so.1`, `ld-linux-armhf.so.3`, …).
  It probably happens to work on the device because `/lib:/usr/lib` come first
  in `LD_LIBRARY_PATH`, but the QEMU `v1root` is broken by it and the release
  userapp should be rebuilt.
