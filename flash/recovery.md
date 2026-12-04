# Brick recovery and first flash (V1)

This covers the official Walksnail serial/USB recovery procedure and the two
OpenSnail paths that use the same hardware. Read the whole page before starting.

## Hardware setup (official procedure)

1. Tools: 1.5 mm hex driver, USB 2.0 flash drive, Micro-USB OTG adapter, 3-pin
   header, USB-to-TTL UART adapter (3.3 V).
2. Open the goggles: remove the face foam, four screws, disconnect antenna,
   screen ribbon, power-board, 6-pin and 2-pin cables, remove the main board.
3. Solder the 3-pin header to the UART pads; reconnect the 6-pin power cable.
4. UART: adapter **3.3 V**, TX→RX, RX→TX, GND→GND.
5. Serial terminal: **115200 8N1**, flow control **off** (no XON/XOFF).
6. USB stick in the Micro-USB OTG adapter, plugged into the board.
7. Power on with the goggles switch; keep a fan on the board.

> The official procedure itself proves that U-Boot can enumerate and read the USB
> stick over the OTG port. That is also what makes the USB-boot path below
> possible.

## Path A — official recovery / restore stock firmware

Use this to unbrick, or to return to stock after trying OpenSnail.

1. Download the official goggle firmware.
2. Copy it to the USB stick and rename it exactly:

   ```text
   walksnail-upgrade-sirius-0.0.0.1.img
   ```

   U-Boot contains the filename prefix `walksnail-upgrade-sirius` at file offset
   `0x5b1d4`; the version suffix is added by the upgrade code.
3. With the power switch **off**, plug in the battery.
4. **Press and hold `u`** on the serial keyboard while switching power on.
5. Release `u` once the console starts printing.
6. Wait ~5 minutes. Success ends with:

   ```text
   ... upgrade finish, please reset the board...
   ```

7. Power off, disconnect battery/UART/USB, reassemble.

If no upgrade prompt appears, repeat the power-on while holding `u`.

**Important:** this path runs U-Boot's `do_upgrade` stack, which prints
`Verify upgrade image...` and `Verify upgrade image success`, and aborts on
`signature verify failed` / `sanity check failed`. A modified OTA will **not**
flash here. Do not rename an OpenSnail image to the official filename and expect
it to work.

## Path B — flash OpenSnail through the U-Boot prompt (unverified)

This uses the same UART and USB stick, but stops at the U-Boot prompt instead of
launching the verified USB updater.

1. Put the OpenSnail image on the USB stick (FAT partition, root):

   ```text
   opensnail-userapp.img          (from work/flash-sd/)
   stock-userapp-recovery.img     (keep this too)
   ```

2. Power on and **tap Enter repeatedly** during the 1-second `bootdelay` to stop
   autoboot. Do **not** hold `u`.
3. At the U-Boot prompt, discover the USB device:

   ```text
   usb start
   usb storage
   usb part
   fatls usb 0:1
   ```

   Use the device/partition shown by `usb part` (commonly `0:1`).
4. Probe QSPI and load the image:

   ```text
   qspi probe 50000000 slow 4b
   fatload usb 0:1 0x82000000 opensnail-userapp.img
   ```

5. Write both `userapp` slots (absolute offsets):

   ```text
   qspi update 0x82000000 0x1060000 0xD00000
   fatload usb 0:1 0x82000000 opensnail-userapp.img
   qspi update 0x82000000 0x1D60000 0xD00000
   reset
   ```

`qspi update` erases, writes, reads back and compares. Stop on any error and
capture the UART log.

If `usb` is unavailable in your U-Boot build, use an SD card instead (`mmc
list`, `mmc dev`, `fatload mmc 0:1 ...`) with the same `qspi update` commands.

## Path C — boot from USB without flashing (temporary)

Once at the U-Boot prompt, a custom kernel/DTB can be booted entirely in RAM.
This does not touch QSPI and does not involve the OTA signature.

```text
usb start
fatload usb 0:1 0x82000000 Image
fatload usb 0:1 0x84000000 my-board.dtb
bootm 0x82000000 - 0x84000000
```

The kernel must carry its own initramfs (or otherwise find a root filesystem).
This is the "boot momentarily from USB" path. It disappears on reset.

## Recovering from a bad OpenSnail flash

The boot chain (ROM/SPL/U-Boot/kernel) is untouched by the OpenSnail write, so
U-Boot always comes back:

- Re-enter U-Boot (tap Enter at power-on) and write
  `stock-userapp-recovery.img` to **both** slots with Path B's commands.
- Or run the official Path A with the stock `walksnail-upgrade-...img`.
- The stock recovery image is the padded, unmodified V1 JFFS2 payload
  (SHA-256 `5fc91cf1...147c`).

## Does USB boot risk the hardware?

- The manual path (`usb start`, `usb part`, `fatls`, `fatload`, `bootm`) only
  reads the USB stick and runs the image in RAM. It does **not** write QSPI, the
  environment, or any partition. A `reset` returns the stock firmware.
- The `u`-key path is different: it runs U-Boot's `artousb` upgrade, which calls
  the `mtd_upgrade_*`/file functions and **does write flash**. Do not use it for
  a temporary boot, and do not interrupt it.
- Normal power-on does not auto-upgrade from USB: the V1 `bootcmd` is
  `qspi probe ...; qspi loadpart ... kernel; qspi loadpart ... dtb; bootm ...`.
- Residual risks are software/thermal, not physical: keep the fan on; a custom
  kernel/DTB that misconfigures clocks, regulators or DDR can hang or corrupt
  data. Start from a DTB matching the board, and avoid undocumented PMU/DDR
  register writes.
- Commands that change persistent state and should be avoided unless intended:
  `usbboot`, `saveenv`, `qspi write/update/erase`, `nand`, `mmc write`, `dfu`.
- Loading at `0x82000000` is safe: it is the same address the stock `bootcmd`
  uses for the kernel. Do not load over U-Boot at `0x81c00000`.

## Safety rules

- Never interrupt `qspi update` or the official upgrade.
- Keep the fan on; the board runs without the shell during recovery.
- Keep an untouched copy of the official firmware and the stock recovery image.
- Do not write `userapp` with an unpadded short image; stale JFFS2 nodes can be
  merged. Use the 13 MiB padded images.