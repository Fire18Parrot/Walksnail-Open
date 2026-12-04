# Old-firmware root credentials

The Linux root account uses an md5crypt hash embedded in the kernel initramfs
(`/etc/passwd`; `/etc/shadow` is empty). Extracted from the images:

| Image | Root hash | Notes |
|---|---|---|
| `Avatar_Gnd_20.22.4.img` (alpha) | `$1$GwSWKfha$iuZRv1S/PQxIoIPNgFT68/` | password = **`artosyn`** (verified with `crypt()`) |
| `Avatar_Gnd_23.23.4.img` | `$1$ShTcuFXK$uvha4kRPm.fu7REVAQLNt1` | same as Sky; plaintext not `artisan`/`artosyn` |
| Sky `kernel0` initramfs | `$1$ShTcuFXK$uvha4kRPm.fu7REVAQLNt1` | same hash as 23.23.4 |

So the alpha (20.22.4) is a **known-root** build: `root` / `artosyn` gives a
shell over the `ttyS0` console. The 23.23.4/Sky/V1-era hash is a different,
still-unknown secret (GPU md5crypt crack ongoing; plus `artisan`, `artosyn` and
variants ruled out).

`Avatar_Gnd_20.22.4.img` is a properly signed OTA (see `ota-signature.md`), so
the official USB recovery flashes it. That shell is an unverified write channel
(`flash_erase` + `dd`, or `artosyn-upgrade.sh`, or `ar_flash_program` via the
vendor tools), which is the practical way to install a custom `userapp` without
the OTA signature.

Layout note: both old images use a single `userapp` partition and a single
`dtb`, unlike the current 39.44.18 dual-`userapp0/1` + `uiapp` layout, so a
downgrade flash rewrites the partition layout/GPT.

## Confirmed on hardware: 39.44.18 running with `artosyn` root

The 39.44.18 OTA **does not ship a kernel** (see `firmware-inventory.md`;
extraction shows only `env0, optee0, uboot0, dtb0, userapp0, uiapp, a7_rtos`).
The root hash lives in the **kernel's built-in initramfs**, so it is whatever
kernel is installed:

- Device started on 20.22.4 (alpha kernel, `$1$GwSWKfha$… = artosyn`).
- Applying the official 39.44.18 OTA upgrades the userapp/UI/RTOS/dtb/optee/
  uboot but leaves the kernel untouched.
- Result on hardware: the UI reports **39.44.18**, FPV links to a VTX, and
  `root` / **`artosyn`** still logs in on `ttyS0`.

So "39.44.18 with `artosyn` root" is expected on this upgrade path — root is
tied to the surviving alpha kernel, not to the userapp version. **Flashing a
different kernel (`gnd2426`) would change root to the unknown
`$1$ShTcuFXK$…` hash**, so keep the alpha kernel if known root is wanted (or
patch that kernel's initramfs hash / boot a custom initramfs).

Also confirmed: baseband/FPV works fine with the alpha kernel + 39 userapp, so
a kernel↔RTOS mismatch is *not* a concern; the earlier SD-boot baseband failure
was an artifact of the SD environment (no flash-backed factory/baseband state).

## Patched `gnd2426` kernel (known root, prepared)

The newest V1 kernel (`gnd2426`, the kernel staged in `work/usb-boot39` and
extracted as `work/gnd2426_extracted/kernel.img`) ships the unknown
`$1$ShTcuFXK$…` hash. It has been patched to the alpha `artosyn` hash:

| Item | Value |
|---|---|
| Patched image | `work/gnd39/kernel_artosyn.img` |
| Staged copy | `work/usb-boot39/kernel.img` (stock backup: `kernel.img.stock`) |
| Size | `8075136` bytes (unchanged) |
| SHA-256 | `9cb42d14b8cf36fad1b7e3179f287655f713779b2c82ed674843cbbc877cbff7` |
| Old hash | `$1$ShTcuFXK$uvha4kRPm.fu7REVAQLNt1` |
| New hash | `$1$GwSWKfha$iuZRv1S/PQxIoIPNgFT68/` (`artosyn`) |
| Hash file offset | `0x4062d6` (4,219,606) |
| uImage `ih_dcrc` | `4cd8a0cf` → `c915d10f` |
| uImage `ih_hcrc` | `eba2ec11` → `a77439af` |

Why an in-place patch is safe here:

- The hash is an md5crypt string of fixed length (34 bytes); only ASCII digest
  bytes change, so the passwd line, the cpio file size and the initramfs size
  are unchanged.
- The hash appears as an **LZ4 literal** in both nested frames: the outer
  legacy-LZ4 frame that holds the compressed kernel, and the inner legacy-LZ4
  frame that holds the newc cpio initramfs. Legacy LZ4 has no block or content
  checksums, and no cpio file checksums are used (`070701`, not `070702`).
- The only integrity check over the image is the uImage header (U-Boot); both
  CRCs were recomputed and verified.

Verification performed:

1. Decoded the outer frame (14,822,304 bytes); exactly 30 of the 34 hash bytes
   differ from the stock decode.
2. Decoded the inner frame (7,132,672 bytes) and parsed the 465-entry cpio.
3. `/etc/passwd` now reads
   `root:$1$GwSWKfha$iuZRv1S/PQxIoIPNgFT68/:0:0:root:/root:/bin/sh`.
4. `openssl passwd -1 -salt GwSWKfha artosyn` equals the stored hash.

Reproduce or re-verify:

```sh
tools/patch-kernel-root.py work/gnd2426_extracted/kernel.img work/gnd39/kernel_artosyn.img
tools/patch-kernel-root.py --verify-only work/gnd39/kernel_artosyn.img
```

The running goggles still use the **alpha** kernel, which already has this
hash. The patched `gnd2426` image only matters if that kernel is installed or
SD-booted; nothing has been flashed.

## Reproduce the extraction

```
work/venv/bin/python work/otra_extract.py Avatar_Gnd_20.22.4.img work/alpha_extracted
# the root line appears as LZ4 literals inside the uImage payload:
strings -a work/alpha_extracted/kernel.img | grep '\$1\$'
```

`work/venv/bin/jefferson` extracts the old `userapp` JFFS2 (the `/local` tree);
the root filesystem itself is the LZ4-compressed cpio initramfs inside the kernel.
