# Booting a custom userland from the SD card (no flash writes)

**Status: working.** The stock AR9201 kernel boots from the SD card via U-Boot,
unpacks *our* initramfs on top of its built-in one, and runs our `/init`
(selected with `rdinit=`). Nothing is written to flash; `reset` returns to the
stock firmware.

Verified output:

```text
Starting kernel ...
===========================================================
  Walksnail-Open custom initramfs  --  booted from SD card
  kernel: Linux (none) 4.9.38 #6 SMP Sat Jun 25 21:31:31 CST 2022 armv7l GNU/Linux
===========================================================
[walksnail-open] starting plugin layer (/plugins)
[walksnail-open] plugin log: /tmp/walksnail-open-plugins.log
[walksnail-open] dropping to root shell
/ #
```

## Files (built on the host)

| File | What |
|---|---|
| `work/usb-boot/kernel.img` | stock alpha uImage kernel (unchanged) |
| `work/usb-boot/dtb.img` | stock alpha device tree |
| `work/usb-boot/walksnail-open-initrd.img` | **our** initramfs, wrapped as a U-Boot `RAMDISK` uImage |
| `tools/mk-custom-initramfs.sh` | builds the initramfs tree (static busybox + `plugin-layer/overlay/plugins` + our `/init`) |
| `tools/mkuimage.py` | wraps the cpio as a uImage (`--type 3`) |

`walksnail-open-initrd.img` payload is an **uncompressed newc cpio** (see constraints).

For the 39.44.18 test set (`work/usb-boot39/`), `kernel.img` is the patched
`gnd2426` image: root is `artosyn` and the stock copy is kept as
`kernel.img.stock` (see `analysis/old-firmware-root.md` for the hash, offsets
and verification). The alpha set above is unchanged and already has the same
root password.

## U-Boot recipe

```text
setenv initrd_high 0xffffffff
setenv bootargs console=ttyS0,115200,earlyprintk loglevel=1,quiet ddr_type=4 ddr_freq=2133 ddr_width=32 mem=0x20000000@0x80000000 mtdparts=40c00000.qspi:64k@0(romcode),512k(spl0),512k(spl1),64k(gpt),2M(factory),3584K(logo),64K(env0),64K(env1),256K(optee0),256K(optee1),512K(uboot0),512K(uboot1),8M(kernel),64K(dtb),29824K(userapp),6M(a7_rtos) part_info=3927 rdinit=/walksnail-open-init

fatload mmc 0:1 0x83000000 kernel.img
fatload mmc 0:1 0x85000000 walksnail-open-initrd.img
fatload mmc 0:1 0x83800000 dtb.img
bootm 0x83000000 0x85000000 0x83800000
```

Notes:
- `setenv` is **RAM-only**; re-run `setenv bootargs …` after every power cycle
  (or `saveenv` once to persist — that *does* write flash).
- Kernel at `0x83000000`, dtb at `0x83800000`, initrd staged at `0x85000000`.
- Replace `kernel.img`/`dtb.img` with any AR9201 build. Boot is fully reversible:
  `reset` (or power-cycle) returns to the stock flash boot.

## Three constraints discovered on hardware (all solved)

1. **U-Boot rejects a raw ramdisk** (`Wrong Ramdisk Image Format`) unless
   `CONFIG_SUPPORT_RAW_INITRD` is set. **Fix:** wrap the cpio as a uImage,
   `type=RAMDISK(3)`, `comp=0` (`tools/mkuimage.py --type 3 --comp 0 …`).

2. **U-Boot's ramdisk relocation is broken** on this build
   (`Failed to allocate … below 0x6320f000` — an address outside DRAM).
   **Fix:** `setenv initrd_high 0xffffffff` (use the initrd where loaded).

3. **The vendor kernel has no gzip ramdisk decompressor**
   (`RAMDISK: gzip decompressor not configured!` → panic in `rd_load_image`), so
   a `.gz` initramfs falls through to the block-initrd path. **Fix:** ship an
   **uncompressed** newc cpio; `populate_rootfs` then unpacks it as an initramfs
   with no decompressor.

4. **The vendor initramfs ships its own `/init`** (an ELF binary) which wins if
   we also use `/init`. **Fix:** name ours `/walksnail-open-init` and pass
   `rdinit=/walksnail-open-init`.

Because an external initrd is unpacked **on top of** the built-in one, files we
ship overwrite same-named vendor files, and vendor files we don't ship remain
(hence the merged `/` with `doc/ local/ factory/ …` alongside our `plugins/`).

## What this enables

- Run *any* AR9201 kernel + *any* initramfs from the SD card, repeatedly, with
  no flash wear and no brick risk — a full test bench for the plugin layer.
- The plugin layer (`/plugins/pluginctl`, `supervisor.sh`) is present in the
  custom image; `sh /plugins/pluginctl` and `cat /tmp/walksnail-open-plugins.log`
  exercise it.

## Next steps

- Wire persistent features into the custom initramfs (root shell, dropbear,
  plugin autostart, mount of a writable data partition).
- Optionally fold the real `userapp` (`/local`) into the boot so the normal
  services run, giving a complete replacement firmware that can later be
  flashed once (the original goal).
