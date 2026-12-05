# Install Walksnail-Open (Goggles V1)

Full step-by-step guide with images:
**[docs/install.md](docs/install.md)** — website:
<https://fire18parrot.github.io/Walksnail-Open/install.html>

Prebuilt images:
<https://github.com/Fire18Parrot/Walksnail-Open/releases/tag/images-39.44.18>
(build them yourself: [docs/prebuilt.md](docs/prebuilt.md)).

![Flash chain](docs/images/flash-chain.svg)

## Read this first

A stock 39.44.18 goggles has **no known root password** and **no known U-Boot
console token**, and it rejects unsigned OTA images. You must flash the
**signed alpha 20.22.4** firmware first: it is the write channel.

Passwords are lowercase exactly: **root / `artosyn`**, **U-Boot /
`welcome2anddy`**.

## Hardware

- 3.3 V USB-to-UART adapter (3.3 V logic only).
- FAT32 microSD card.
- USB data cable.
- Screwdriver.
- Alpha OTA: <https://walksnail.app/firmware/avatar/20.22.4>
- Official 39.44.18 OTA.

## 1. Open the goggles and wire UART

1. Remove the face foam and four screws; disconnect the antenna, screen ribbon,
   power board, and the 6-pin / 2-pin cables; lift the main board.
2. Find the **internal micro-USB OTG port** (used later for the RNDIS link,
   file transfer, and web UI).
3. Solder three wires to the **3-pin UART0 pads**.
4. UART adapter: **GND↔GND, TX→RX, RX→TX**, 3.3 V.
5. Terminal: **115200 8N1**, no flow control (`ttyS0`).
6. Keep a fan on the board.

## 2. Downgrade to alpha (known root)

1. Download `Avatar_Gnd_20.22.4.img`.
2. Rename it to a higher version, keeping the prefix and suffix, e.g.
   `Avatar_Gnd_99.99.99.img`. The updater checks the first three numeric fields
   of the filename; the payload is still the signed alpha image.
3. Copy it to the SD card root.
4. Insert the card, power on, and run the normal update. If no prompt appears,
   hold the **match/link key** for about 8 seconds until the beep.
5. After reboot: UART login **root / `artosyn`**. U-Boot (Enter during
   `bootdelay`) is **`welcome2anddy`**.

## 3. Apply the official 39.44.18 OTA

Put `Avatar_Gnd_39.44.18.img` on the SD card and run the normal update. The OTA
rewrites the GPT to the 39 layout and writes the 39 userapp/UI/RTOS/dtb/optee/
U-Boot, but **ships no kernel**, so the alpha kernel survives and root stays
`artosyn`.

## 4. Write the patched U-Boot from Linux

`userapp0` is the live `/local` slot; `uboot0` is not mounted, so write only
`uboot0` from the root shell:

```sh
cd /record
sh write-mtd.sh uboot0 uboot0.img
```

`uboot0.img` is `uboot0-v1-welcome2anddy.img` from the release (or
`work/uboot0_v1_welcome2anddy.img`; 498048 bytes, SHA-256
`58c07b1ed04a625a9d3ec0b2d66170fb80b7a6823e4ced9a8ec258c6d7c41eef`).
Power-cycle, then enter U-Boot with **`welcome2anddy`**.

## 5. Write the userapp and kernel from U-Boot

Copy the release's `walksnail-open-userapp-39.44.18.img` (as `walksnail-open-userapp.img`)
and `kernel-gnd2426-artosyn.img` (as `kernel.img`) to the SD card root. Local
builds are `work/userapp0_walksnail-open_full.img` and `work/gnd39/kernel_artosyn.img`.

```text
qspi probe 50000000 slow 4b
mmc list
mmc dev 0
mmc part
fatls mmc 0:1
fatload mmc 0:1 0x82000000 walksnail-open-userapp.img
qspi update 0x82000000 0x1060000 0xD00000
fatload mmc 0:1 0x82000000 walksnail-open-userapp.img
qspi update 0x82000000 0x1D60000 0xD00000
fatload mmc 0:1 0x82000000 kernel.img
qspi update 0x82000000 0x840000 0x7B3780
reset
```

Replace `mmc 0:1` with the device/partition shown by `mmc list` / `mmc part`.
Stop on any error. `qspi update` erases, writes, reads back, and compares.

## 6. Use the menus

- Web: **http://192.168.3.100:8080/** (host side `192.168.3.1/24`, no auth).
- On-screen: hold **BACK** until the menu opens.

Do **not** kill or restart `GlassesUI`; stale UI threads can keep UDP 6222 bound
and break the stock keys until a power cycle.

## Alternative: no userapp/kernel/U-Boot flash

After step 3 you are already rooted. To install only the menus, use the SD kit:

```sh
sh /record/install-modmenu.sh
```

This writes only `/local/plugins` and the `run.sh` hook.

## Recovery

Enter the patched U-Boot and write `stock-userapp-recovery.img`
(`work/userapp0_stock_padded.img`) to both userapp slots, or re-flash the signed
alpha OTA and repeat. Keep the alpha/39 OTAs and the stock recovery image.
Never interrupt `qspi update` or the official upgrade.
