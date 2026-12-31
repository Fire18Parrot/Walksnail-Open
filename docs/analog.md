---
layout: page
title: Analog (alpha)
---

**Status: alpha, bench-tested only. Not usable for flying.**

The goggles can show an analog FM FPV camera using their own HD radio, with no added
receiver module and no USB capture. The picture is greyscale and soft, but it is live,
locked, and about 40 ms behind the camera.

![Live analog video received by the goggles' own radio](images/analog-live.gif)

*An NTSC camera on an analog VTX at 5917 MHz, received by the goggles' Artosyn radio.
Rendered offline from a raw capture of the radio's gain updates (the goggles' screen shows the same picture live at about 45 fps).*

## What works

| | |
|---|---|
| Picture | NTSC, 480 interlaced lines, greyscale |
| Latency | about 40 ms, camera to goggles screen |
| Screen | 960 × 720 in the middle of the goggles' display, about 50 fps |
| Lock | line rate, phase and vertical sync locked in about 2 s, then within 0.025 line |
| PC preview | `avpreview.py` serves the same picture as a web page on your computer |
| Hardware changes | none; everything runs from RAM and is undone on exit or power-cycle |

## Limits

- **About 12 picture samples per line.** The horizontal detail is like a 12-pixel-wide image;
  vertical detail is much better. You see big shapes, the horizon and light against dark, not
  gates, wires or branches.
- **No colour, and no way to add it in software.** Colour needs the 3.58 MHz colour subcarrier;
  the signal path we use stops at about 100 kHz. See below.
- **One channel, set by hand.** Tested with a VTX on 5917 MHz.
- **No OSD and no recording.**

## How it works

The goggles' radio is built for Walksnail's digital link and has no analog FM demodulator or
raw sample output (we checked the whole readable address space: see the research log).
It does have an automatic gain control (AGC) that reports, for each of its four receive
chains, how much gain it needs right now.

1. **Slope detection.** The receiver is tuned 10 MHz away from the analog carrier, onto the
   edge of its own channel filter. FM video moves the carrier up and down in frequency, so the
   signal slides along the filter edge and gets stronger or weaker with the picture.
2. **The AGC is the detector.** The AGC follows those level changes and updates its 6-bit gain
   index every 5.16 µs. `avlive` reads the four indexes about 4 million times a second and
   records every change. Their sum is the video signal (inverted).
3. **Undo the loop.** The AGC only corrects part of each step; `avlive` undoes that to recover
   sharper edges.
4. **Lock to the TV timing.** A tracker finds the line rate (15734.5 Hz), the horizontal
   blanking interval and the vertical sync from the signal itself, and keeps them locked.
5. **Less transmit time.** The goggles normally transmit for part of every 7 ms frame, which
   blanks the receiver. `avlive` shortens that broadcast slot and lengthens the receive slot
   (two frame-duration registers), so the receiver hears the camera about 88 % of the time.
   The values are restored on exit.
6. **Draw.** Each gain update is written into a 48 × 240 image per field at its line position;
   the two fields are interleaved, cleaned up (motion-adaptive noise filter, lines missed during
   transmit filled from the other field) and drawn on the goggles' screen.

The AGC measures power over about 8–10 µs, so detail finer than that is averaged away inside
the chip before software sees it. We looked for a register that makes the AGC update faster or
average over less time, and for any raw sample buffer anywhere in the chip; neither turned up.
That is why the picture is soft and greyscale.

## Trying it

With the [`analog` plugin](https://github.com/Fire18Parrot/Walksnail-Open/tree/main/plugin-layer/overlay/plugins/examples/analog)
installed and `avlive` on the SD card, start and stop it from the mod menu. To run it by hand:

You need rooted goggles with a root shell over USB (see [Install](install.html)), an
analog VTX on 5917 MHz, and the ARM toolchain. Tools and build:
[`tools/analog/`](https://github.com/Fire18Parrot/Walksnail-Open/tree/main/tools/analog).

```sh
# on the goggles, binaries copied to /tmp/wo
cd /tmp/wo && ./avlive 0x8888c862 -1 600     # 10 minutes; Ctrl-C to stop and restore
```

```sh
# on the PC: live preview at http://localhost:8765/
python3 tools/analog/avpreview.py ./gssh.sh 8765
```

`gssh.sh` is any script that runs its arguments on the goggles over SSH.

**Safety.** `avlive` only writes three radio registers, in RAM, and restores them on exit; a
power-cycle restores them too. Do not experiment with other frame-timing values: changing a
frame entry's type (`0x040`–`0x05f`) or a receive-slot duration above `0x8000` freezes the
radio until a power-cycle. Never reboot the goggles with the `reboot` command (it crashes on
this device); power-cycle them.

## Research log

The full story, including what did not work, is in
[analysis/rtos-iq-hunt.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/rtos-iq-hunt.md):
the search for a raw I/Q tap, the slope-detection discovery, the gain-loop measurements, the
frame-timing registers, the colour investigation and the full address-map sweep.

Routes closed most recently (December 2026):

- **The decoder's de-interleave buffer** (`0x30170000`) responds to the analog signal as
  ~192 frequency cells per decode (~12.6 kHz apart, ~2.4 MHz wide), but carries no usable phase
  and its rows are not in time order, so no picture comes out of it.
- **The sweep energy detector** (`0x528`) latches once per 7.16 ms radio frame whatever its
  integration window is set to (tested on hardware), so it is slower than the gain loop.
- **The RF calibration routine, the frequency-offset estimator and the packet buffers** hold
  no sample data.

The gain loop (about 190,000 values a second) remains the fastest signal-carrying register.
Code and raw captures for all of this are in
[`research/`](https://github.com/Fire18Parrot/Walksnail-Open/tree/main/research) and the
[research-data-2026-12](https://github.com/Fire18Parrot/Walksnail-Open/releases/tag/research-data-2026-12)
release.

