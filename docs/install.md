---
layout: page
title: Install
---

Walksnail-Open adds a plugin layer and two menus to the **Walksnail Avatar HD Goggles
V1** (Fat Shark Dominator HD). The menus are easy to install **once the goggles
are rooted**. Getting root is the part that needs the firmware chain below.

![Walksnail-Open flash chain](images/flash-chain.svg)

## Experimental: root over USB, without soldering

> **Confirmed on a V1** (39.44.27, `ucmd id` -> `uid=0(root)`, read-only), and on
> the Goggles X. It is new, so keep the UART route below ready in case a step
> fails: a broken `run.sh` can only be repaired over UART.

The stock firmware runs commands sent over USB HID as root. You still open the
goggles to reach the internal micro-USB port, but you solder and flash nothing.
On a Linux PC with Python 3, libusb and OpenSSH, from a clone of this repository:

```sh
python3 tools/goggles-usb-root.py check      # read-only: root? which goggles?
python3 tools/goggles-usb-root.py enroll     # trust an SSH key until power-off
python3 tools/goggles-usb-root.py ssh        # root shell
python3 tools/goggles-usb-root.py persist    # trust the key after every boot too
python3 tools/goggles-usb-root.py remove     # undo persist
```

- Switch the goggles on and wait about 20 seconds before running `check`. If it
  reports missing USB permission, it prints the one-time fix.
- For SSH, give the PC's new USB network interface the address `192.168.3.1/24`.
- `persist` adds one line to `/local/shell/run.sh`, after checking the edit and
  saving the original as `/local/.sshkey/run.sh.orig`. It writes no flash
  partition, but a broken `run.sh` can only be repaired over UART.
- The root password stays unknown; you log in with the key.
- With a root shell you can use the
  [SD-kit install](#alternative-sd-kit-install-without-the-userappkernelu-boot-flash).

### One command for the plugin layer

With root over USB, [`tools/goggles-flash.py`](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/tools/goggles-flash.py)
installs the mod menu and the base plugins into the live system in one step (it
enrolls the SSH key, copies the kit over the USB/RNDIS link and runs the
installer):

```sh
python3 tools/goggles-flash.py plugins
```

The same tool stages the 39.44.27 firmware for the goggles' own SD update, or
copies it onto the goggles' SD card over SSH. The firmware write itself is
triggered on the goggles (or over U-Boot/UART) -- it rewrites the inactive A/B
slot and cannot be driven blindly from the host:

```sh
python3 tools/goggles-flash.py stage /path/to/sdcard      # lay the image on a card
python3 tools/goggles-flash.py push-ota                    # or copy it to the goggles' SD
```

See the [39.44.27 release notes](https://github.com/Fire18Parrot/Walksnail-Open/releases/tag/images-39.44.27-v1)
for what that image contains.

**Stock menu reacts while the mod menu is open?** The `images-39.44.27-v1` image
was built without the key shim. Run `python3 tools/goggles-flash.py plugins`,
then switch the goggles off and on once.

## Why the alpha firmware comes first

A stock 39.44.18 unit has no usable write channel:

- the Linux root password is the unknown `$1$ShTcuFXK$…` hash;
- the U-Boot console asks for an unknown MD5 token;
- the OTA updater rejects unsigned images (RSA/SHA-256).

The alpha **20.22.4** OTA is a **signed** Walksnail image, and it ships a known
root password and a plaintext U-Boot password. Flashing it first gives you a
root shell and a U-Boot console; those are the write channels used for the
Walksnail-Open images. **You cannot skip this step and start with the modified
`userapp`.**

> The passwords are lowercase exactly:
> **root / `artosyn`** and **U-Boot / `welcome2anddy`**.

## Where the passwords live (why they survive each step)

Neither password is stored in the user partitions, so wiping or replacing
`userapp` never resets them. Each one lives inside a single flash image and
changes only when that image is rewritten:

| Password | Stored in | Replaced by |
|---|---|---|
| Linux `root` | `/etc/passwd` inside the **kernel's built-in initramfs** (`/etc/shadow` is empty) | anything that writes the `kernel` partition |
| U-Boot console | the **`uboot0`** image | anything that writes `uboot0` |

What each step writes, and the passwords afterwards:

| After step | `kernel` | `uboot0` | root | U-Boot |
|---|---|---|---|---|
| Stock 39.44.18 | gnd2426 (stock) | 39 build | unknown | unknown |
| 2. Alpha 20.22.4 OTA | alpha | alpha | `artosyn` | `welcome2anddy` |
| 3. Official 39.44.18 OTA | **alpha (kept: the 39 OTA has no kernel)** | 39 build | `artosyn` | unknown |
| 4. Patched U-Boot from Linux | alpha | patched | `artosyn` | `welcome2anddy` |
| 5. Patched kernel from U-Boot | gnd2426 **with the hash patched to `artosyn`** | patched | `artosyn` | `welcome2anddy` |

- The **39.44.18 OTA ships no kernel** (it writes `env0`, `optee0`, `uboot0`,
  `dtb0`, `userapp0`, `uiapp` and `a7_rtos`), so the alpha kernel and its
  `artosyn` root survive step 3. Verified on hardware.
- Step 3 does overwrite `uboot0`, which is why step 4 restores the patched U-Boot
  from the still-working Linux root shell.
- Step 5 installs **gnd2426**, the newest V1 kernel (from the last firmware
  that updated the kernel). The stock image carries the unknown hash;
  [`tools/patch-kernel-root.py`](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/tools/patch-kernel-root.py)
  swaps it for the `artosyn` hash and recomputes the uImage CRCs. After this the
  goggles run the latest kernel and the 39.44.18 userland with known root.
- **Future official OTAs:** an OTA that contains `uboot0` resets the U-Boot
  password, and one that contains a kernel resets root. Before applying any
  newer OTA, list its partitions (`tools/otra_extract.py`); if it carries a
  kernel, re-flash the patched kernel afterwards from U-Boot. If root is lost
  but U-Boot still accepts `welcome2anddy`, step 5 alone restores it.

## What you need

- A **3.3 V** USB-to-UART adapter (do **not** use 5 V or RS-232 levels).
- A microSD card with a **FAT32** partition.
- A USB data cable (for the RNDIS link / web UI later).
- A small screwdriver to open the goggles.
- The alpha OTA from Walksnail:
  <https://walksnail.app/firmware/avatar/20.22.4>
  (`Avatar_Gnd_20.22.4.img`).
- The official 39.44.18 OTA (`Avatar_Gnd_39.44.18.img`).
- The Walksnail-Open images. Download the
  [prebuilt release](https://github.com/Fire18Parrot/Walksnail-Open/releases/tag/images-39.44.18)
  or build them yourself (see [Prebuilt images](prebuilt.html)):
  `walksnail-open-userapp-39.44.18.img`,
  `kernel-gnd2426-artosyn.img`,
  `uboot0-v1-welcome2anddy.img`,
  `stock-userapp-recovery.img` (recovery).

## 1. Open the goggles and wire UART

1. Remove the face foam and the four screws. Disconnect the antenna, screen
   ribbon, power board, and the 6-pin and 2-pin cables, then lift the main
   board.
2. Locate the **internal micro-USB OTG port**. You will use it later for the
   RNDIS link, faster file transfer, and the web UI at `192.168.3.100`.
3. Locate the **3-pin UART0 pads**. Solder three wires to them.
4. Connect the UART adapter: **GND↔GND, adapter TX→target RX, adapter RX→target
   TX**. Use 3.3 V logic only.
5. Open the serial terminal at **115200 8N1, no flow control** (the console is
   `ttyS0`).
6. Keep a fan on the board whenever it is powered outside the shell.

## 2. Downgrade to alpha 20.22.4 (known root)

1. Download `Avatar_Gnd_20.22.4.img`.
2. Rename it to a version **higher than the goggles currently run**, keeping the
   `Avatar_Gnd_` prefix and `.img` suffix, for example:

   ```text
   Avatar_Gnd_99.99.99.img
   ```

   The goggles' updater parses the first three numeric fields of the filename
   for the anti-downgrade check. The payload is still the signed 20.22.4 image,
   so the RSA check passes.
3. Copy it to the **root** of the FAT32 SD card.
4. Insert the card, power on the goggles, and run the **normal update
   procedure** (accept the on-screen update prompt).
   If no prompt appears, hold the **match / link key** (key type 5) for about
   **8 seconds** until the upgrade beep, then release. This is the same
   `fpv_key_thread` → `need_upgrade` path used by the stock updater.
5. Do not interrupt the update. When it finishes, the goggles reboot into
   **20.22.4**.

Verify over UART:

```text
art_sirius login: root
Password: artosyn
~ # cat /etc/sdk.version
```

At the U-Boot prompt the password is **`welcome2anddy`**. Tap Enter repeatedly
during the 1-second `bootdelay` to stop autoboot.

At this point you have the two write channels: the Linux root shell and the
U-Boot console.

## 3. Apply the official 39.44.18 OTA

The Walksnail-Open `userapp` and kernel are built for the 39.44.18 layout
(`userapp0` / `userapp1` / `uiapp`), so restore that userland now.

1. Put the official signed `Avatar_Gnd_39.44.18.img` on the SD card root.
2. Run the normal update again from the alpha system.
3. The OTA rewrites the GPT to the 39 layout and writes `userapp0`, `uiapp`,
   `dtb0`, `optee0`, `uboot0` and `a7_rtos`. It **contains no kernel**, so the
   alpha kernel survives and **root is still `artosyn`**.
4. The 39 OTA also replaces `uboot0` with the 39 build, whose console token is
   unknown again. That is expected: the next step restores the patched U-Boot
   from the Linux root shell.

Verify: the UI reports **39.44.18**, and `root` / `artosyn` still logs in.

## 4. Write the patched U-Boot from Linux

`userapp0` is the **live** slot: the initramfs selects it via `part_info` and
mounts it at `/local`. Do **not** erase it from Linux. `uboot0` is not mounted,
so it is safe to write from the root shell.

Copy these to the SD card root:

- `uboot0-v1-welcome2anddy.img` (release) or
  `work/uboot0_v1_welcome2anddy.img` → rename/copy to `uboot0.img`
- [`write-mtd.sh`](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/flash/write-mtd.sh)
  (also in the release) → `write-mtd.sh`

On the goggles (UART or SSH):

```sh
cd /record
sha256sum uboot0.img
sh write-mtd.sh uboot0 uboot0.img
```

If the card is mounted elsewhere (for example `/media/mmcblk0p1`), `cd` there
instead; the script writes its backup next to the image.

Expected size and hash:

```text
498048 bytes
58c07b1ed04a625a9d3ec0b2d66170fb80b7a6823e4ced9a8ec258c6d7c41eef
```

`write-mtd.sh` backs up the current `uboot0` to `/record` first, then erases,
writes, and verifies the readback. **Do not reboot after a mismatch**; restore
the backup printed by the script.

Power-cycle. Tap Enter during `bootdelay`; the U-Boot console now opens with
**`welcome2anddy`**.

## 5. Write the Walksnail-Open userapp and patched kernel from U-Boot

`userapp0` is live, so write both userapp slots and the kernel from the U-Boot
prompt, not from Linux.

Copy these to the SD card root:

| File on SD | Release asset / local source | Size |
|---|---|---:|
| `walksnail-open-userapp.img` | `walksnail-open-userapp-39.44.18.img` / `work/userapp0_walksnail-open_full.img` | `13631488` (`0xD00000`) |
| `kernel.img` | `kernel-gnd2426-artosyn.img` / `work/gnd39/kernel_artosyn.img` | `8075136` (`0x7B3780`) |
| `stock-userapp-recovery.img` | `stock-userapp-recovery.img` / `work/userapp0_stock_padded.img` | `13631488` |

At the U-Boot prompt, run these one at a time and inspect every result:

```text
qspi probe 50000000 slow 4b
mmc list
mmc dev 0
mmc part
fatls mmc 0:1
```

If the probe fails, try `qspi probe 100000000 slow 4b` (the 39.44.18 U-Boot's
default `bootcmd` uses 100 MHz). If `mmc 0:1` is not the SD FAT partition, use
the device/partition shown by `mmc list` / `mmc part`.

```text
fatload mmc 0:1 0x82000000 walksnail-open-userapp.img
qspi update 0x82000000 0x1060000 0xD00000
fatload mmc 0:1 0x82000000 walksnail-open-userapp.img
qspi update 0x82000000 0x1D60000 0xD00000
fatload mmc 0:1 0x82000000 kernel.img
qspi update 0x82000000 0x840000 0x7B3780
reset
```

`qspi update` erases, writes, reads back, and compares. **Stop on any error**
and capture the complete UART log. The repeated `fatload` is deliberate: it
reloads known-good data before the second slot write.

## 6. Verify Walksnail-Open

Let the goggles boot normally. The modified userapp starts the plugin
supervisor from `/local/shell/run.sh`.

Over UART or SSH:

```sh
/local/plugins/pluginctl list
/local/plugins/pluginctl doctor
```

`modmenu` and `webui` should be present with `AUTO yes` and a running PID.

- **Web menu:** `http://192.168.3.100:8080/` over the internal USB link. Set the
  host side of the RNDIS interface to `192.168.3.1/24`. There is **no
  authentication**, so keep it on the private USB link.
- **On-screen menu:** hold **BACK** until the long-press fires (about 1–2 s).
  UP/DOWN move, MIDDLE selects, BACK closes.

![On-screen mod menu](images/modmenu.png)

Do **not** kill or restart `GlassesUI`: stale display threads can keep UDP port
6222 bound and break the stock keys until a power cycle.

## Alternative: SD-kit install without the userapp/kernel/U-Boot flash

After step 3 (or the experimental USB route) you have a rooted 39.44.18 system. If you only want the
menus, skip steps 4–5 and install the plugin layer into the live `/local`:

```sh
cp flash/modmenu-sd/plugins.tar.gz       /path/to/sdcard/
cp flash/modmenu-sd/install-modmenu.sh   /path/to/sdcard/
```

then, on the goggles:

```sh
sh /record/install-modmenu.sh
```

This writes only `/local/plugins` and one boot hook in `/local/shell/run.sh`.
It does not touch the kernel, DTB, U-Boot, RTOS, or the verified boot chain.

## Recovery

- **Userapp fails to mount / stock services fail:** enter the patched U-Boot
  (`welcome2anddy`) and write `stock-userapp-recovery.img` to both slots:

  ```text
  qspi probe 50000000 slow 4b
  mmc dev 0
  fatload mmc 0:1 0x82000000 stock-userapp-recovery.img
  qspi update 0x82000000 0x1060000 0xD00000
  fatload mmc 0:1 0x82000000 stock-userapp-recovery.img
  qspi update 0x82000000 0x1D60000 0xD00000
  reset
  ```

- **Back to a known root/U-Boot:** re-flash the signed alpha OTA with the
  renamed file, then repeat from step 3.
- **Keep** the alpha OTA, the official 39.44.18 OTA, and the padded stock
  recovery image. Never interrupt `qspi update` or the official upgrade.

## Images and offsets

| Image | Absolute QSPI offset | Length | SHA-256 |
|---|---:|---:|---|
| `uboot0` (patched) | `0x740000` | `0x80000` | `58c07b1e…c41eef` |
| `kernel` (patched gnd2426) | `0x840000` | `0x800000` | `9cb42d14…cbff7` |
| `userapp0` | `0x1060000` | `0xD00000` | `3679668a…179cf0d` |
| `userapp1` | `0x1D60000` | `0xD00000` | same image |

These are absolute offsets for U-Boot's `qspi update`; it does not add
`0x110000`. `userapp0` is the live slot (`part_info` bit 11, mounted at
`/local`); `userapp1` is written for completeness.

## Troubleshooting

- `pluginctl doctor` checks the layer and supervisor.
- Logs: `/local/log/plugins/supervisor.log`, `modmenu.log`, `webui.log`.
- Web UI does not load: check `ip addr` on the RNDIS interface
  (`192.168.3.100`) and `pluginctl list`.
- Stock keys stop working after a manual `GlassesUI` restart: the old UI
  threads can hold UDP 6222. **Do not kill/restart `GlassesUI`**; power-cycle.
- Menu flicker is the stock UI repainting its OSD over the menu.
- Disable a plugin at boot:
  `/local/plugins/pluginctl disable webui` (or `modmenu`).

## FAQ

- **My SD card slot doesn't work.** A user reports that the updater also reads
  the update image from a **USB flash drive on a micro-USB OTG adapter**, with no
  external power for the drive. The U-Boot steps (`fatload mmc 0:1 …`) still
  read from the SD slot; without a working slot, write those images from Linux
  only where the guide says it is safe (`uboot0`), or ask on Discord first.
- **Can I skip the alpha firmware?** No. It is the only signed image with known
  passwords; see the tables above.
- **Will a factory reset or a `userapp` reflash bring back the unknown password?**
  No. Root is in the kernel and the U-Boot password is in `uboot0`.
- **Can the V1 receive Walksnail Avatar V2/Mini 1S, or other-brand HD VTXs?**
  Not yet. Cross-compatibility needs firmware patching and is being worked on;
  follow the Discord for progress.
- **Analog video?** The V1 hardware cannot demodulate FM video directly. The
  closest result is a low-resolution image from the receiver's gain control; see
  [Analog](analog.html).

## Getting help

Stuck on a step? Ask on the [Discord](https://discord.gg/EjU3ak7sn) or email
[cynyxaerospace@gmail.com](mailto:cynyxaerospace@gmail.com). Include your
firmware version and the exact output you see.
