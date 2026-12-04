# A7 baseband RTOS image loading and CPU start

Status: static reverse engineering of the V1 userspace loader. No modified RTOS
image has been run on hardware.

## Why this component matters

`a7_rtos.bin` contains the FreeRTOS baseband/RF control code: RF8003/RF8003S
register programming, channel scanning, PHY/MAC state machines, LDPC/HARQ buffer
setup, and the ICC peer used by Linux. Understanding its loader is a prerequisite
for instrumenting or replacing any of that code.

## Loader call sites

`boot_assist` is present at `work/fs/userapp/usr/bin/boot_assist` (ARMhf ELF,
stripped, but its boot routines remain in `.dynsym`).

V1 `work/fs/userapp/shell/run.sh`:

- lines 216–222, normal `mtd_mnt=1` path: `boot_assist /dev/$2 --size0
  0x8000000 --cmdline "factory_dir=/local/factory/"` (with `smmu_enable` for
  `board_type == 1`).
- line 227, development/NFS path: `boot_assist /mnt/a7_rtos.nonsec.img ...`.

Sky `work/fs_sky/userapp/shell/run.sh` line 310 instead uses `/dev/$3`.
Sky `rcS` lines 552–555 passes `gAPP flashtype a7_rtos_part ceva0...` to
`run.sh`, so `$3` is the RTOS MTD block device there.

**Open issue:** the V1 OTA omits the kernel/initramfs, so the V1 `rcS` argument
order cannot be checked against the V1 `run.sh` use of `$2`. The intended normal
source is the raw `a7_rtos` MTD partition, but this argument discrepancy must be
resolved on a live V1 console before automating an RTOS replacement.

## Exported boot routines

Addresses below are ELF virtual addresses with the Thumb bit removed.

| Function | VA | Size | Evidence |
|---|---:|---:|---|
| `boot_checksum` | `0x11d78` | 282 | byte-sum comparison |
| `boot_start_a7` | `0x11e94` | 358 | `/dev/mem`, config registers, GIC |
| `boot_up_a7` | `0x11ffc` | 32 | calls `boot_start_a7(*r0)` |
| `boot_load_img` | `0x1201c` | 640 | OTRA header, read, checksum, copy |
| `boot_set_boot_args` | `0x12394` | 486 | RTOS command line setup |
| `boot_load_dtb` | `0x1257c` | 356 | optional DTB loading |

Disassembly command used:

```sh
work/venv/bin/python tools/armdis.py \
  work/fs/userapp/usr/bin/boot_assist 0x1201c 640 --thumb
```

## Image validation in `boot_load_img`

The loader reads a `0x40`-byte header and checks the first word against
`0x4152544f` (`OTRA`). It then uses:

| Header offset | Use in `boot_load_img` |
|---|---|
| `+0x0c` | load/entry address; aligned down to a 4 KiB boundary |
| `+0x10` | payload size; aligned up for the allocation/mapping |
| `+0x24` | expected checksum |

For `work/gnd_extracted/a7_rtos.img`:

- `+0x0c = 0x8a000800`
- `+0x10 = 0x48dc4c`
- `+0x24 = 0x1b15c73b`
- payload begins at file offset `0x40`

The checksum loop at `0x120c4`–`0x121d0` sums every payload byte and compares
the 32-bit sum with header `+0x24`. `boot_checksum` implements the same
algorithm: return `0` when `expected == sum(payload_bytes)`, otherwise `-1`.
After a match, the payload is copied into the allocated/mapped buffer.

**Confirmed:** there is no RSA, SHA-256, public-key, or signature verification in
`boot_load_img` or `boot_start_a7`. Relevant error strings are `open %s fail`,
`read header fail`, `Read img fail`, and `Checksum img fail`; there is no
signature failure string in `boot_assist`.

This is different from the full OTA updater, which does perform RSA signature
verification. A custom RTOS image therefore does not need Walksnail's OTA signing
key to satisfy this userspace loader. It still needs the correct OTRA fields,
checksum, memory layout, and hardware initialization.

## CPU start sequence in `boot_start_a7`

The function maps physical memory through `/dev/mem` and performs the following:

1. Map `0x60610000`, length `0x1000`.
2. Store the entry address argument at mapped offset `0x2c`, physical
   **`0x6061002c`**.
3. Clear mapped offset `0x48`, physical **`0x60610048`**, then poll it until it
   becomes nonzero (RTOS-ready indication).
4. Map `0x2c001000`, length `0x1000`, and write `0x00080000` at offset `0xf00`,
   physical **`0x2c001f00`**.

`0x2c001f00` is consistent with GIC `GICD_SGIR` when the distributor is based at
`0x2c001000`. The value `0x00080000` has CPU target-list byte `0x08`, which
selects **CPU 3** for SGI 0. This supports the model that Linux starts the
baseband FreeRTOS image on the fourth Cortex-A7 core. The SGI interpretation is a
register-level inference; it has not been confirmed by executing on the goggles.

The same `0x60610000` configuration block is referenced elsewhere: U-Boot reads
`0x6061003c` when deriving `bootm_boot_mode`.

## Security and feature implications

- The verified ROM/SPL/U-Boot chain is not involved in this userspace RTOS load.
- A modified RTOS is a separate, higher-risk modification than the JFFS2 plugin
  layer: a bad image can disable the digital link and may hang CPU 3.
- The plugin base image does **not** modify `a7_rtos`.
- A first safe instrumentation goal is a small RTOS patch that preserves the
  original vector table, init, ICC protocol, and link state machines while adding
  logging or a controlled register-read service.
- Raw IQ access is **not** established by this loader finding. The existing RTOS
  still exposes demodulated packet/slot and sweep/energy interfaces; a custom
  image only gives us a way to test undocumented baseband registers, not proof
  that an IQ stream exists.

## Next experiments

1. Resolve the V1 `run.sh` `$2` argument on a live serial console (`cat
   /proc/mtd`, `ps`, and the exact boot log) before changing the RTOS partition.
2. Build a host tool that verifies/recomputes the `+0x24` byte sum and preserves
   the original header and entry.
3. Make a byte-identical repack, then a one-byte logging-only patch; test only
   with the stock RTOS image available for U-Boot recovery.
4. Enumerate the ICC message IDs and shared-memory ownership before attempting
   any RF/baseband register experiment.
