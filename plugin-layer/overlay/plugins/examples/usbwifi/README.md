# usbwifi — USB Wi-Fi / FPV dongle bring-up

Groundwork for turning the Walksnail goggles into a **multi-system FPV
receiver** using an external RTL8812xU USB dongle, since the goggles' own
AR8003/AR9201 radio exposes no CPU-visible I/Q tap (see
`analysis/rtos-iq-hunt.md`).

## What this plugin does

- **v0.1:** detects an RTL8812xU dongle on the goggles' internal micro-USB (OTG) port and logs
  what enumerates, to `/record/usbwifi/usbwifi.log` (USB **host-mode** state +
  chip names by USB ID).
- **v0.2:** for **AU-class** Wi-Fi dongles (RTL8812AU/RTL8821AU — the chips
  `8812au.ko` binds), runs the **captive-portal Wi-Fi setup** flow below and
  rejoins saved credentials on later plug-ins.

## Captive-portal Wi-Fi setup (v0.2)

Goal: join the goggles to your **home Wi-Fi** through an external USB dongle,
using only what the device already has (kernel 4.9.38 wext, busybox) plus six
static ARM binaries built on the laptop (see `analysis/usbwifi-driver-abi.md`).

Flow when a supported dongle enumerates (AU-class `8811au/8812au`, or
RTL8812CU/8822CU `0bda:c82c`/`0bda:c812` with the wext `88x2cu.ko`):

1. `start.sh` → `ap-up.sh`: `insmod` the matching wext-only module
   (`8811au.ko`/`8812au.ko`, or `88x2cu.ko`), then
   **hostapd** (driver `rtl871xdrv`) brings up an open AP
   **`AnalogAvatar-Setup`** on `192.168.77.1`, **dnsmasq** serves DHCP +
   DNS catch-all (every name → the portal IP, so phones' captive-portal
   probes hit us), and the tiny **`portal`** server (portal.c, ~450 lines,
   static, no libs) serves the setup page.
2. Connect a phone to `AnalogAvatar-Setup` → the portal page pops → enter
   home SSID/password → `POST /apply` → portal validates (printable ASCII,
   1–32 SSID, ≤64 pass), writes `/record/usbwifi/creds.env` atomically, and
   forks **`apply-creds.sh`**.
3. `apply-creds.sh`: stops the AP stack, writes a wext `wpa_supplicant.conf`,
   starts **wpa_supplicant** (STA) + **udhcpc** (vendor's own
   `/etc/udhcpc.script`), waits ≤25 s for a lease, and publishes the result
   to `/record/usbwifi/status.txt`.
4. On the next plug-in (or reboot), `start.sh` finds `creds.env` and rejoins
   the home network directly; a failed rejoin falls back to the setup AP.

Binaries (`hostapd`, `wpa_supplicant`, `dnsmasq`, `portal`) deploy to
`<plugin>/bin/` or `/record/usbwifi/bin/`; modules to `<plugin>/<name>.ko`,
`/record/usbwifi/<name>.ko` or `/record/usbwifi/mods/<name>.ko`.

**Do not load `cfg80211.ko`.** The vendor kernel has no cfg80211/mac80211 and
its exact config is unknown; a cfg80211 built against the reconstructed tree
panics in `regulatory_init` (workqueue/spinlock layout mismatch). The
`88x2cu.ko` in this tree is built **wext-only** — verify with
`nm -u 88x2cu.ko | grep -c cfg80211` → `0` before shipping a rebuild.

| Knob (usbwifi.env) | Default | Meaning |
|---|---|---|
| `USBWIFI_AP` | `1` | 0 = disable AP/rejoin flow |
| `USBWIFI_REJOIN` | `1` | 0 = always show setup AP |
| `USBWIFI_AP_SSID` | `AnalogAvatar-Setup` | setup AP name |
| `USBWIFI_AP_CHAN` | `1` | setup AP channel |
| `USBWIFI_AP_IP` | `192.168.77.1` | gateway/portal IP |
| `USBWIFI_IFACE` | auto | force the wlan interface |
| `USBWIFI_KO` | auto | kernel module path |

The devourer/WFB path is untouched: set `USBWIFI_AP=0` (or use a BU/CU/EU
chip) and `USBWIFI_DRIVER` works as before.

### Switching modes

The single OTG port (internal micro-USB) can carry either the Wi-Fi kernel driver or the
userspace SDR/FPV driver, not both. Two helpers flip the mode, stop the
running stack, unload the old module and restart the plugin:

```sh
sh /local/plugins/usbwifi/wifi-mode.sh       # kernel Wi-Fi (AP/portal/rejoin)
sh /local/plugins/usbwifi/devourer-mode.sh   # raw SDR / devourer, no kernel driver
```

Replug the dongle after a switch (or `pluginctl restart usbwifi`). In Wi-Fi
mode the goggles either join the saved network (`/record/usbwifi/creds.env`)
or raise `AnalogAvatar-Setup` on `192.168.77.1`.

## Hardware facts (this SoC)

- The **only OTG-capable port is the micro-USB on the motherboard** (inside the
  goggles). The outside USB-C carries video only and cannot host a device.
- The micro-USB is a **DWC3 dual-role** port with an **xHCI host** stack. Host mode is
  **cable-driven**: plug the dongle through a **micro-USB OTG adapter** and
  the adapter's grounded ID pin flips the port to host (`extcon .../state` → `USB_HOST=1`).
- It is a **single port**: in host mode the RNDIS link to the PC is gone, so
  this plugin logs to the SD card and keeps running.
- **No kernel build environment on the device** (no module build dir, no
  kernel source/config) → modules must be **cross-built on the laptop**
  against the vendor 4.9.38 headers. Done: a wext-only `8812au.ko` (PM/cfg80211
  refs stripped, vermagic matched) gives a real `wlan0` netdev — see
  `analysis/usbwifi-driver-abi.md`. The vendor initramfs also ships an 8188fu
  path (`/etc/init.d/start_usbwifi.sh`), but its cfg80211/mac80211 modules are
  not present in `/local/mod`, so that path is dead on this firmware.
- Alternative for WFB monitor/injection without a netdev: the **userspace
  `devourer` libusb driver** (no kernel module needed).

## Chip → capability (why the model matters)

| Chip | USB ID | WFB (OpenIPC/RubyFPV) | Raw-IQ SDR (kepyur) |
|------|--------|-----------------------|---------------------|
| RTL8812AU | `0bda:8812` | ✅ monitor+inject | ❌ no LA block |
| RTL8812BU | `0bda:b812` | ✅ | ✅ up to 40 MS/s (USB3) |
| RTL8812CU | `0bda:c812` | ✅ | ⚠️ ~2.5–5 MS/s (USB2) |
| RTL8812EU | `0bda:a81a` | ✅ | ✅ (8822C path) |

The **AU is for the WFB/monitor path only** (no SDR). The CU/BU/EU carry the
baseband **LA (logic-analyzer) ADC tap** that `wifi-sdr`/`devourer` stream as
raw I/Q.

## Use

Install and start (logs to SD; survives the RNDIS drop):

```sh
pluginctl install /record/usbwifi-src --enable   # or from SD scan
pluginctl start usbwifi
```

Then plug the dongle via an OTG adapter. Read the result after swapping back to
the PC link:

```sh
cat /record/usbwifi/usbwifi.log
```

Env overrides (`/record/usbwifi/usbwifi.env`): `USBWIFI_SECS` (0=forever),
`USBWIFI_POLL_MS`, `USBWIFI_DRIVER` (path to a userspace driver to exec when a
dongle appears — set this to the devourer binary once built).

## Milestone 2 (next): devourer userspace driver

Cross-compile `OpenIPC/devourer` + `libusb` static for armv7 (musl toolchain in
`work/toolchains/`), install as `/local/plugins/usbwifi/bin/devourer`, point
`USBWIFI_DRIVER` at it. Then monitor-mode RX → wfb-ng → the goggles' hardware
H.265 decoder → `ar_fb` framebuffer for OpenIPC/RubyFPV video.

## Framebuffer mirror (`/dev/fb0` -> MJPEG over HTTP)

The plugin also supervises a tiny viewer daemon: it reads the vendor `arfb`
framebuffer (1280x720 visible, 1920-px row stride, BGRA) and serves JPEG /
MJPEG to any browser.  This is independent of the dongle and starts on every
boot (`fbmirror-up.sh`, watched once a second by `start.sh`).

- Binary: `/record/fbmirror/fbmirror` (static armv7, source in
  `tools/fbmirror/`), started with `-r 10 -q 70 -s 2` (640x360, ~9 fps).
- Defaults live in `fbmirror-up.sh` (`FBMIRROR_PORT` default **8088**; port
  8080 is the goggles' own WebUI).

URLs (replace the IP with the one `apply-creds.sh` reports):

```
http://<goggles-ip>:8088/          HTML page with the live image
http://<goggles-ip>:8088/frame.jpg single JPEG (nice for scripts)
http://<goggles-ip>:8088/stream.mjpg  raw MJPEG (VLC, ffmpeg)
http://<goggles-ip>:8088/info      current settings
```

Notes:
- The daemon `fork()`s per connection; the child must **re-open** `/dev/fb0`
  (the inherited `arfb` mapping faults in the child).
- Full resolution (`-s 1`) is CPU-bound at ~2 fps on the AR9201; `-s 2`
  (640x360) reaches ~9-10 fps and ~280 KB/s.
