# Live analog quality: operating point and the motion-adaptive blend (2026-12-12)

Measured on the goggles with the VTX at 5917 MHz (transmitting, camera live).

## 1. Where the carrier sits on the channel filter — receive LO sweep

`avlive` is tuned 10 MHz above the VTX (PIN `0x8888c862` = 5927.000) so the FM video
moves the carrier up and down the filter's slope and the AGC gain index reproduces it.
The slope is the analog operating point, so it was measured directly: for each LO,
the mean gain index over 1.5 s traces the filter response (higher gain = more
attenuation of the carrier).

| LO (MHz) | mean gain | d(mean)/MHz |
|---|---|---|
| 5922 | 115.4 | — (passband plateau) |
| 5923 | 116.2 | +0.8 |
| 5924 | 118.6 | +2.4 |
| 5925 | 123.7 | +5.1 |
| 5926 | 128.4 | +4.6 |
| 5927 | 134.4 | +6.0 |
| 5928 | 149.9 | **+15.5** |
| 5929 | 163.7 | +13.8 |
| 5930 | 170.6 | +7.0 |
| 5931 | 173.5 | +2.9 |
| 5932 | 175.1 | +1.6 (floor = carrier outside the filter) |

+5927.0 is 0.8 MHz low: the edge runs 5926–5931 (5 MHz wide, the video deviation is
±3.1 MHz), so the midpoint of the edge — where the whole deviation uses the linear
part and neither end bottoms out on the plateau or the floor — is **5927.7–5927.8**.
The argument `0x58f2cb62` (5927.8) is now the plugin default
(`/record/analog/args.txt`).

Picture-level SNR at fixed LO settings is not a usable criterion: repeated grabs of
the same scene vary by more than the difference between neighbouring LOs (the VTX
drifts, and `draw()` re-normalises the levels). The filter response above is the
stable measurement; per-sample video SNR from the raw event dumps tracks it (best at
the steep part, 1.4–2.2 at 5926–5927, falling to 0.7 at 5929).

## 2. Sampling limit

The AGC gain loop updates every ~4.1 µs median, i.e. **~16 samples per line** at
15.734 kHz (188 k events/s, phase uniformly spread). `ALPHA` (the loop-correction
factor used to undo the AGC's partial step) was swept offline on one 11 s dump:
SNR 1.57 at 0.30, 1.45 at 0.45, 1.38 at 0.55, 1.32 at 0.85 — flat, 0.55 is kept.

## 3. Motion-adaptive temporal blend (default now)

The denoiser's temporal blend used to average every cell by a fixed factor, which
smears moving edges. `put()` now uses a smooth motion test (`AVLIVE_MTHR`, x4 gain
units, default 140 ≈ 2× one sample's noise): a change below it is averaged as before,
above 2× it is taken immediately, linear in between. Static pictures are unchanged
(contrast/noise 50.1/3.96 vs 49.4/3.59 before), moving ones are no longer dragged.

## 4. Recovery note (important)

Chrome: never `kill -9` avlive. A SIGKILL'd instance leaves the baseband frame engine
frozen — every BB word stops changing, the AGC reads static, and avlive exits with
"no gain changes from the radio". A `SIGTERM` (pluginctl stop / killall -TERM) restores
the registers cleanly. From the frozen state:

```sh
/local/usr/bin/rtcmd stop_bb; sleep 1; /local/usr/bin/rtcmd start_bb
```

then start the plugin again. Verified: 0x60680400 went from a frozen word to
changing on every read.

## 5. Tools

- `tools/analog/avgrab.py` — pull frames (and optionally a 24-frame stack) from the
  goggles' avlive over the SSH helper; `--pin/--sharp/--persist/--stack`.
- `tools/analog/sw_lo.py` and `/tmp/opencode/avana.py` are the throwaway LO/SNR
  harnesses used for the table above.
