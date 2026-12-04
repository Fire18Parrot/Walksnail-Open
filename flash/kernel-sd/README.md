# Flashing the patched `gnd2426` kernel from SD

This writes the patched kernel (root password `artosyn`) to the `kernel` MTD
partition. It is a **raw partition write**, not an OTRA update, so the vendor
signature check is not involved.

> The stock verifier is bypassed, but a bad write can still brick the unit until
> the official USB recovery (hold `u`) is used. Keep the alpha OTA and a UART
> adapter available.

## Prepare the card

On the host:

```sh
mkdir -p /media/card          # your mounted FAT32 SD card
cp work/gnd39/kernel_artosyn.img /media/card/kernel.img
cp flash/kernel-sd/flash-kernel.sh /media/card/
sync
```

The prebuilt bundle is also in `work/kernel-flash-sd/`:

- `kernel.img` — patched `gnd2426`, SHA-256
  `9cb42d14b8cf36fad1b7e3179f287655f713779b2c82ed674843cbbc877cbff7`
- `flash-kernel.sh`
- `SHA256SUMS.txt`

## Run on the goggles

From a serial or SSH root shell (the stock SD automount is `/record`):

```sh
cd /record
sha256sum kernel.img
sh flash-kernel.sh /record/kernel.img
```

The script:

1. finds the `kernel` partition in `/proc/mtd` (mtd13 on the 39 layout),
2. backs up the current partition to `/record/kernel-backup-mtd13.img`,
3. erases and writes the image,
4. reads it back and compares SHA-256,
5. prints `READBACK OK` and stops.

It does **not** reboot. Power-cycle manually after `READBACK OK`.

## Recovery

If the unit does not boot:

1. Restore the backup from the SD card if you can still reach a shell, or
2. use the official alpha USB recovery (`Avatar_Gnd_20.22.4.img`, hold `u`),
   which restores a known kernel and the `artosyn` root password.

The patched kernel is the newest V1 ground kernel (`Linux 4.9.38`, Jul 2022);
the stock one has an unknown root hash. The boot-time uImage CRCs were
recomputed and the decoded initramfs was verified (see
`analysis/old-firmware-root.md`).
