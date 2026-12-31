---
layout: page
title: Install
---

This installs Walksnail-Open on the **Walksnail Avatar HD Goggles V1** (Fat Shark
Dominator HD) over the goggles' internal USB port. There is no soldering, no UART
adapter and no alpha firmware.

For the Goggles X, see [Goggles X](goggles-x.html).

> **How well tested is this?** Each step below has run on a V1 that was already
> rooted. A V1 that was never rooted ships the same USB service, so it should
> behave the same, but nobody has reported trying it yet. Step 2 only reads, so
> it's a safe way to find out. If it fails, use the [UART install](install-uart.html).

## What you need

- A screwdriver to open the goggles.
- A micro-USB **data** cable.
- A Linux PC with Git, Python 3, libusb 1.0 and OpenSSH.
- For the firmware update only: a FAT32 microSD card, a fully charged battery,
  and the [GitHub CLI](https://cli.github.com) (`gh`), logged in, for the download.

A 3.3 V UART adapter isn't needed to install, but it is the way back if a firmware
write goes wrong.

## 1. Connect the goggles

1. Remove the face foam and the four screws, then lift the main board far enough
   to reach the **internal micro-USB port**. Keep a fan on the board while it runs
   outside the shell.
2. Connect the port to the PC, switch the goggles on and wait about 30 seconds.
3. Get the tools:

   ```sh
   git clone https://github.com/Fire18Parrot/Walksnail-Open
   cd Walksnail-Open
   ```

4. Give the PC's new USB network interface the address `192.168.3.1/24`. The
   goggles are `192.168.3.100`.

## 2. Check that USB root works

```sh
python3 tools/goggles-usb-root.py check
```

This only reads. It should end with `root over USB works: uid=0(root)`. If it
reports missing USB permission, it prints a one-time fix.

## 3. Update the firmware (optional)

The mod menu also runs on stock 39.44.18, so you can skip to step 4. The
[39.44.27 image](https://github.com/Fire18Parrot/Walksnail-Open/releases/tag/images-39.44.27-v1)
brings the newer firmware, which Caddx no longer released for the V1. Head tracking
does not work on it.

With the SD card in the PC:

```sh
python3 tools/goggles-flash.py stage /path/to/sdcard
```

Or, with the card in the goggles:

```sh
python3 tools/goggles-flash.py push-ota
```

Both download the image and check it. Then, on the goggles:

1. Make sure the battery is full, and that no other `Avatar_Gnd_*.img` is in the
   root of the card.
   If the goggles already run 39.44.27, rename the file to `Avatar_Gnd_99.44.27.img`.
2. Accept the update prompt, or hold the **match/link key** for about 8 seconds
   until the beep.
3. **Do not switch the goggles off while they write.** They restart by themselves.

The update goes to the spare system slot and includes the U-Boot with the known
console password `welcome2anddy`. The kernel is left alone. Anything you changed
under `/local` stays behind in the old slot, so do step 4 after the update.

## 4. Install the mod menu and plugins

```sh
python3 tools/goggles-flash.py plugins
```

Then **switch the goggles off and on once**. This loads the key shim, which stops
the stock menu from reacting while the mod menu is open. Run the command again if
you want to check: it says whether the shim is active.

## 5. Use it

- **On-screen menu:** hold **BACK** for 1-2 seconds. UP/DOWN move, MIDDLE selects,
  BACK closes.
- **Web menu:** <http://192.168.3.100:8080/> over USB. It has **no password**, so
  keep it on the private USB link.

![On-screen mod menu](images/modmenu.png)

## Root shell

```sh
python3 tools/goggles-usb-root.py enroll     # trust an SSH key until power-off
python3 tools/goggles-usb-root.py ssh        # open a root shell
python3 tools/goggles-usb-root.py persist    # keep trusting the key after a restart
python3 tools/goggles-usb-root.py remove     # undo persist
```

`persist` adds one line to `/local/shell/run.sh` and keeps the original as
`/local/.sshkey/run.sh.orig`. You don't need to know the root password. If you want
password login, the [UART install](install-uart.html) covers the patched kernel.

## If something goes wrong

- **The stock menu still reacts while the mod menu is open:** run step 4, then
  switch the goggles off and on. 39.44.27 images downloaded before 31 December
  2026 were built without the shim.
- **"No upgrade" on the update screen:** nothing was written. Check that the card
  has exactly one `Avatar_Gnd_*.img` in its root and that the file is complete.
- **Go back to 39.44.18:** `stage --rollback` also puts `Avatar_Gnd_99.44.18.img`
  on the card. Remove the 39.44.27 file before you update.
- **The goggles no longer start:** you need UART. See
  [Recovery](install-uart.html#recovery).
- **Stock keys stopped working:** don't kill or restart `GlassesUI`; switch the
  goggles off and on.
- **The web menu doesn't load:** check that the PC has `192.168.3.1/24`.

## FAQ

- **Do I still need the alpha 20.22.4 firmware?** No, unless USB root fails.
- **Can the V1 receive Avatar V2/Mini 1S or other-brand HD VTXs?** Not yet.
- **Analog video?** Only a low-resolution picture; see [Analog](analog.html).

Stuck? Ask on the [Discord](https://discord.gg/EjU3ak7sn) or email
[cynyxaerospace@gmail.com](mailto:cynyxaerospace@gmail.com) with your firmware
version and the exact output.
