# dongle-sdr/: analog FPV preview from a Realtek USB Wi-Fi adapter used as an SDR

These scripts receive analog FPV video with a Realtek 88x2 USB Wi-Fi adapter (RTL8812CU / RTL8812EU)
running as a raw-I/Q receiver. They were written as a reference receiver and test bench for the
goggles' analog work: same VTX, same 5.9 GHz channel, but a receiver whose raw samples we can read.

They run on a **PC**, not on the goggles, and depend on
**[snokvist/wifi-sdr](https://github.com/snokvist/wifi-sdr)** (GPL-2.0), which turns the adapter's
logic-analyser tap into a continuous I/Q stream, and on its
[devourer](https://github.com/snokvist/devourer) userspace driver. That project is not copied here; build
it from upstream. These scripts were used with upstream commit `ff78f1d` plus the one-line change in
`wifi-sdr-receiver.patch` (apply the explicit DFIR setting on the 8822C too).

| File | What it does |
|---|---|
| `wsdr_ref.py`, `wsdr_ref2.py` … `wsdr_ref8.py` | Successive live analog previews (FM discriminator → line/field lock → window). `wsdr_ref8.py` is the latest: vertical lock from the VTX's own vsync, RTL8822C at 2.5 MS/s |
| `cu-test.sh` | Check an RTL8812CU on both paths (rtw88 monitor mode, then wifi-sdr) |
| `cu-analog.sh` | Analog raw-I/Q capture on the 8812CU, AGC and fixed gain, VTX on ~5917 MHz (ch 183) |
| `cu-cont.sh` | Continuous streaming test at 2.5 and 5 MS/s |
| `cu-dfir.sh` | Gapped 20/10 MS/s captures with the DFIR setting |
| `cu-la-time.sh`, `cu-la-time2.sh` | Measure one logic-analyser capture cycle over USB (devourer) |
| `cu-unbind.sh`, `cu-rebind.sh` | Take the adapter from the rtw88 kernel driver and give it back |

Paths: set `WSDR_DIR` to your wifi-sdr checkout and `DEVOURER_DIR` to devourer (defaults:
`./wifi-sdr`, `./devourer`). The `cu-*.sh` scripts unbind the kernel Wi-Fi driver and need root.

Captures made with these tools (`cs16`, int16 I/Q with a JSON sidecar each: analog VTX on ch 183 at
2.5 MS/s, gapped 5/20 MS/s, empty-channel references) are in the
[research-data-2026-12](https://github.com/Fire18Parrot/Walksnail-Open/releases/tag/research-data-2026-12)
release as `walksnail-open-dongle-iq-captures-2026-12.tar.zst`.

The **goggles-side Wi-Fi mod** (the same kind of adapter plugged into the goggles for Wi-Fi, file transfer
and an MJPEG mirror of the display) is the `usbwifi` plugin in
`plugin-layer/overlay/plugins/examples/usbwifi/` and `tools/fbmirror/`.
