---
layout: page
title: Wi-Fi mod
---

The goggles have no Wi-Fi of their own. The **usbwifi** plugin adds it through an external Realtek USB
Wi-Fi adapter on the goggles' **internal micro-USB port** (on the motherboard): join your home network, transfer files over SSH, and watch the
goggles' screen live in a browser.

**Status: experimental.** It works on the developers' units; expect rough edges.

## What you need

- Goggles with Walksnail-Open installed ([Install](install.html)).
- A **micro-USB OTG adapter** (or OTG cable) for the internal micro-USB port on the motherboard. That port is
  the **only OTG-capable port**; the outside USB-C port carries video only and cannot host a USB device.
- A supported adapter:

| Chip | USB ID | Wi-Fi (this mod) | Notes |
|---|---|---|---|
| RTL8812AU / RTL8821AU | `0bda:8812` … | yes (`8812au.ko` / `8811au.ko`) | no raw-I/Q tap |
| RTL8812CU / RTL8822CU | `0bda:c812`, `0bda:c82c` | yes (`88x2cu.ko`) | also usable as a raw-I/Q SDR |
| RTL8812BU, RTL8812EU | `0bda:b812`, `0bda:a81a` | not yet | SDR / devourer path only |

The internal micro-USB is also the port the PC's USB (RNDIS) link uses, so while the adapter is plugged in that
link is gone.
The plugin logs to `/record/usbwifi/` so you can read what happened afterwards.

## First setup (captive portal)

1. Plug the adapter into the internal micro-USB port through the OTG adapter.
2. The goggles load the Wi-Fi driver and open an open access point, **`AnalogAvatar-Setup`**
   (`192.168.77.1`).
3. Join it with a phone. The setup page opens by itself (or browse to `http://192.168.77.1/`).
4. Enter your home network name and password. The goggles save them to `/record/usbwifi/creds.env`,
   drop the access point and join your network.
5. On later plug-ins and reboots they rejoin directly. If the rejoin fails they fall back to the setup
   access point.

The address they got is in `/record/usbwifi/status.txt`, or check your router.

## What you can do on Wi-Fi

- **Screen mirror:** `http://<goggles-ip>:8088/` shows the goggles' display live (MJPEG, 640×360 at
  about 9 frames/s). `/frame.jpg` is a single frame, `/stream.mjpg` the raw stream for VLC or ffmpeg.
  The mirror also runs over the USB link when no adapter is plugged in.
- **SSH and file transfer:** `ssh root@<goggles-ip>` with the same root password as over USB.
- **Web menu:** `http://<goggles-ip>:8080/`. It has **no authentication**, so only use it on a network
  you trust.

## Wi-Fi mode vs SDR mode

The same adapter can run either the kernel Wi-Fi driver or the userspace raw-radio driver (devourer), not
both. Switch with:

```sh
sh /local/plugins/usbwifi/wifi-mode.sh       # kernel Wi-Fi: setup portal / rejoin
sh /local/plugins/usbwifi/devourer-mode.sh   # raw SDR / devourer, no kernel driver
```

then replug the adapter. Settings live in `/record/usbwifi/usbwifi.env` (access-point name, channel,
address, driver path); the plugin README lists them all.

## Limits

- The stock kernel has no `cfg80211`/`mac80211`, so the drivers are cross-built **wext-only** modules.
  **Never load a `cfg80211.ko`**: it panics this kernel.
- Receiving other FPV systems (OpenIPC, RubyFPV) through the adapter is the next milestone, not done yet.
- Analog video through the adapter works on a PC (see
  [`research/dongle-sdr/`](https://github.com/Fire18Parrot/Walksnail-Open/tree/main/research/dongle-sdr)),
  not yet on the goggles.

## Details

- Plugin source and full README:
  [`plugin-layer/overlay/plugins/examples/usbwifi/`](https://github.com/Fire18Parrot/Walksnail-Open/tree/main/plugin-layer/overlay/plugins/examples/usbwifi)
- Screen mirror: [`tools/fbmirror/`](https://github.com/Fire18Parrot/Walksnail-Open/tree/main/tools/fbmirror)
- Driver build and kernel ABI:
  [`analysis/usbwifi-driver-abi.md`](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/usbwifi-driver-abi.md)
