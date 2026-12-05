# V1 firmware boot chain and partition selection

Scope: `Avatar_Gnd_39.44.18.img` (Goggles V1), with the Sky `kernel0`/initramfs
used as the only recovered Linux reference. Statements that depend on the Sky
kernel are marked; the V1 OTA has `upgrade=0` for `kernel` and contains no V1
kernel payload.

## Chain overview

```text
QSPI NOR
  ROM (VA 0x30000000)
    -> SPL / loader.bin (VA 0x30010000)
      -> U-Boot (uboot0 payload VA 0x81c00000)
        -> Linux ARM Image + DTB
          -> initramfs /etc/init.d/rcS
            -> mount userapp at /local
            -> /local/shell/run.sh
              -> stock services + boot_assist (A7 RTOS) + GlassesUI
              -> Walksnail-Open /local/plugins/pluginctl boot (added only in our image)
```

## 1. ROM

`work/gnd_extracted/rom.bin` is linked at `0x30000000` and stored at file offset
zero.

- Main boot routine: `0x3000050c`.
- Prints `Artosyn ROM code`, `V1.01-Mar  3 2026-12:16:09`, `Chip ID:`, and
  `Boot from device:`.
- Boot mode comes from `0x60633100 & 3`.
  - mode `2`: normal QSPI boot, device 0 then fallback device 1
  - modes `0`/`1`: RAM/recovery paths using `0x10010000` / `0x10090000`
  - mode `3`: RAM/recovery path using `0x10000` / `0x90000`
- Normal path calls flash init `0x30000fd8`, then loader `0x30000ac8(1,0)` and
  fallback `0x30000ac8(1,1)`; success goes through `0x30000954` and `blx`.
- `0x3000097c`: OTRA validator.
- `0x30000ac8`: image loader; handles three segments and the checksum at header
  `+0x24`, and stores the entry from `+0x0c` at `0x30180324`.
- `0x300012d0`: flash read/copy; `0x30000d2c`: flash probe.

Observed ROM validation is magic/range/byte-sum validation. No RSA/signature
verification routine was found in the ROM analysis. This does not mean later
stages never authenticate images: the SPL has separate secure and non-secure
paths.

## 2. SPL / `loader.bin`

`loader.bin` uses the ROM container layout:

- load address `0x30010000` at header `+0x0c`
- payload length `0x3f84c` at `+0x10`
- byte-sum `0x17d1ddf` at `+0x24`

Relevant routines:

- `0x30010420`: header validation; rejects non-secure images that carry
  hash/signature/encryption flags.
- `0x30010520`: checksum.
- `0x30010b14`: copy/verify wrapper.

Strings identify `spl_board_load_and_recovery_spi_image`, `parse_image_header`,
`spi_copy_and_security_check`, `jump_to_image_no_args`, and `RSA Signature:`.
The SPL therefore has both non-secure (checksum-only) and secure
(hash/signature/decrypt) code paths. The V1 `env0` contains `bootm_boot_mode=nosec`
and `verify=0`, but stored environment text alone is not authoritative for the
runtime secure mode.

## 3. U-Boot

`work/uboot.bin` is the `uboot0.img` payload, loaded at `0x81c00000`, length
`0x79940`.

- Version string: `U-Boot 2017.07Arto` (build date in the extracted image).
- `0x81c035d8` derives `bootm_boot_mode` from `0x6061003c`: `sec` when the value
  is 1, otherwise `nosec`.
- U-Boot contains Optee hash/RSA verification strings (`Optee verify image`,
  `Hash verify Fail`, `RSA Signature:`).
- Default environment includes a QSPI kernel/DTB load and `bootm`; V1 `env0` uses
  `qspi probe 50000000 slow 4b`, kernel at `0x83000000`, DTB at `0x83800000`, and
  `bootdelay=1`.

### QSPI addressing

`do_qspi_loadpart` at `0x81c14e80` computes:

```text
absolute_flash_offset = 0x110000 + lba_start * block_size
```

It special-cases `dtb`, `dtb0`, and `dtb1` with a `0x20000` cap.

The `qspi` command handler is `0x81c15048`. Its `update` form is:

```text
qspi update <ram_address> <absolute_flash_offset> <length>
```

`update` erases in the flash erase-block size, writes, reads back, and compares.
Numeric offsets passed to `qspi update` are absolute; it does not add `0x110000`.

### GPT and `part_info`

- `0x81c24570` (`is_pte_valid`): a GPT entry is valid when its partition type
  GUID is nonzero.
- `0x81c245c8`: validates the `EFI PART` signature and GPT header CRC32.
- `0x81c250c0`: reads GPT entries (stride `0x80`).
- `0x81c168ac`–`0x81c16e74`: bootargs regeneration and `part_info` construction.
- `0x81c04648`: GPT creation/upgrade helper (`gpt_create`,
  `gpt_fill_pte_upgrade`, `mtd_upgrade_ptbl`), not the runtime A/B selector.

`part_info` is a bitmask. Bit `i` is set when bit 7 of byte `+0x35` in GPT entry
`i` is set. The index follows the OTA partition order below (factory = 0 through
a7_rtos = 14). This Artosyn slot marker is separate from ordinary GPT type-GUID
validity.

The OTA file itself has no real GPT. Its four `EFI PART` byte sequences are in
embedded ARM code. The device GPT is only on flash and is not changed by the
Walksnail-Open `userapp` write.

## 4. Partition map

OTA-relative offset, declared length, and the corresponding absolute QSPI offset
used for raw U-Boot writes:

| Index | Name | OTA offset | Absolute QSPI offset | Length |
|---:|---|---:|---:|---:|
| 0 | factory | `0x10000` | `0x120000` | `0x200000` |
| 1 | logo | `0x210000` | `0x320000` | `0x380000` |
| 2 | env0 | `0x590000` | `0x6a0000` | `0x10000` |
| 3 | env1 | `0x5a0000` | `0x6b0000` | `0x10000` |
| 4 | optee0 | `0x5b0000` | `0x6c0000` | `0x40000` |
| 5 | optee1 | `0x5f0000` | `0x700000` | `0x40000` |
| 6 | uboot0 | `0x630000` | `0x740000` | `0x80000` |
| 7 | uboot1 | `0x6b0000` | `0x7c0000` | `0x80000` |
| 8 | kernel | `0x730000` | `0x840000` | `0x800000` |
| 9 | dtb0 | `0xf30000` | `0x1040000` | `0x10000` |
| 10 | dtb1 | `0xf40000` | `0x1050000` | `0x10000` |
| 11 | userapp0 | `0xf50000` | `0x1060000` | `0xd00000` |
| 12 | userapp1 | `0x1c50000` | `0x1d60000` | `0xd00000` |
| 13 | uiapp | `0x2950000` | `0x2a60000` | `0xf00000` |
| 14 | a7_rtos | `0x3850000` | `0x3960000` | `0x600000` |

Only `userapp0` and `userapp1` are written by the current Walksnail-Open flash plan.

## 5. Linux and DTB

The V1 DTB (`work/gnd_extracted/dtb0.img`) has root compatible
`artosyn,sirius-9201-smart-usbcam`, three `arm,cortex-a7` CPU nodes, GIC at
`0x2c000000`, DesignWare APB UARTs at `0x40500000`–`0x40570000`, and QSPI/NAND at
`0x40c00000`. It has no ADC/IIO video-input node and no MTD partition subnodes.

The recovered Sky kernel is a raw ARM Image at `0x80008000`, Linux 4.9.38, with
machine compatible `artosyn,sirius-demo` (`0x80699570`). The V1 compatible string
is absent from that kernel. Whether the Sky kernel is suitable for V1 hardware is
unresolved; it is used here for static driver/initramfs analysis, not claimed as
a drop-in V1 kernel.

## 6. Initramfs `rcS` and A/B selection

Reference: `work/sky_extracted/initramfs/etc/init.d/rcS` (Sky; V1 initramfs was
not shipped in the V1 OTA).

- `partvalid(n)` parses `part_info` from `/proc/cmdline` with awk and tests bit
  `n`.
- `get_mtd_valid_part("userapp0")` maps an MTD number to the partition bitmask
  using `n = mtdnum - 5` for NOR. If the bit is invalid, it returns `mtdnum+1`,
  selecting the other slot.
- If no plain `userapp` name exists, `get_mtd_char_dev()` uses this dual-slot
  fallback for `userapp0` and `a7_rtos0`.
- The selected `userapp` block device is mounted at `/local` (JFFS2 on V1).
- `factory` and `usr_data` are mounted by their own scripts.
- `run.sh` is invoked with the app profile, flash type, RTOS partition, and CEVA
  partition arguments.

The Walksnail-Open image writes both userapp slots because the live GPT and active
slot cannot be inferred from the OTA.

## 7. Stock userspace launch order

From `work/fs/userapp/shell/run.sh` and `gui_run.sh`:

1. Board GPIO detection: board `0` is the dual-OLED Goggles V1 target.
2. Factory/font/UI partitions and Qt 4.8.7 libraries are prepared.
3. `boot_assist` loads and starts the A7 RTOS (see `analysis/baseband-rtos.md`).
4. SD card is mounted at `/record`; RNDIS/HID gadget is configured.
5. Services include `ar_dbg_service`, `bb_cfg`, `ar_uart_cli`,
   `test_hid_service`, `fpv_beep_service`, and `fpv_grd_service`.
6. `fpv_ldy --type grd --fpv_type $BOARD_VER` starts after `/dev/ar_lancher`
   appears.
7. `bb_match -t 1` and `gui_run.sh` start the link matching and Qt UI path.
8. `GlassesUI` runs as `/tmp/GlassesUI -qws -nomouse -t <board> -v <hw>`.
9. The Walksnail-Open image adds `pluginctl boot "$BOARD_VER" "$HW_VER"` near the end,
   without removing the stock services.

## 8. Trust boundaries relevant to feature work

| Component | Validation observed | Feature implication |
|---|---|---|
| ROM -> SPL | OTRA/range/byte-sum | do not modify for plugins |
| SPL -> U-Boot/OP-TEE | non-secure and secure paths | do not modify for plugins |
| U-Boot -> kernel | mode derived from `0x6061003c` | keep stock kernel/DTB |
| Full OTA updater | SHA-256/RSA in `libar_flash.so` | repacked OTA will not pass without private key |
| `userapp` JFFS2 | mounted by initramfs; no userspace signature check found | preferred persistent feature/plugin layer |
| A7 RTOS via `boot_assist` | OTRA magic + byte-sum | instrumentable in principle, higher risk; see baseband doc |

The supported Walksnail-Open base therefore changes only `userapp`, preserving the
boot chain and stock recovery path.
