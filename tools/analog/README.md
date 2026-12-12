# Analog FM receiver (alpha)

Two receivers live here:

1. **AGC slope detection** (`avlive`) — greyscale, ~12 samples per line, runs today.
2. **Raw I/Q** (`iqrecv` + `iqlib.h`) — full resolution with colour, built from the
   AR8030 design. **Ruled out on the AR9201** by `iqrecv probe` (2026-12-11): no
   CPU-visible sample tap, so this path is for AR8030-family boards.

Start here: [docs/analog.md](../../docs/analog.md). Research log:
[analysis/rtos-iq-hunt.md](../../analysis/rtos-iq-hunt.md) (slope detection) and
[analysis/ar9201-analog-iq.md](../../analysis/ar9201-analog-iq.md) (raw I/Q).

| File | Runs on | What it does |
|---|---|---|
| `avlive.c` | goggles | AGC-slope receiver: reads the four RX chains' gain indexes, locks NTSC timing, draws on `/dev/fb0` |
| `avpreview.py` | PC | starts `avlive` over SSH and serves its picture as an MJPEG page (`http://localhost:8765/`) |
| `iqlib.h` | either | I/Q -> picture: FM discriminator, sync slicer, line/frame timing, NTSC colour (PAL luma) |
| `iqrecv.c` | goggles | `probe` finds the sample tap, `live` decodes on the screen, `rec` dumps raw I/Q |
| `iqtest.c` | PC | synthesises NTSC colour bars -> FM -> 8-bit I/Q, decodes them and scores the result; also replays a capture |
| `bbw.c` | goggles | read/write one baseband register (refuses `0x040`–`0x05f`, `0x1f8`, `>= 0x800`) |
| `bbsweep.c` | goggles | bit and field sweep of the baseband block, measuring the gain loop's update rate (see the hunt log for hazards) |
| `chainph.c` | goggles | timing of each RX chain's gain updates relative to chain 0 |
| `memprobe.c` | goggles | read-only address-map probe, one forked reader per address |
| `gwatch.sh` | PC | ping watchdog: desktop alert + sound when the goggles stop answering, and when they return |

Build (ARM, static musl): `make` (set `CC=` to your `arm-linux-musleabihf-gcc`).
Host test bench: `make iqtest && ./iqtest test`.

## AGC-slope receiver

`avlive` denoises by default (`AVLIVE_NODENOISE=1` turns it off): a 3-field temporal blend
(the motion gate that the noise itself kept resetting is disabled) plus a 5-tap horizontal
kernel, with the unsharp mask cut to a third. Measured on the live VTX (8 s streams,
steady state): frame-to-frame noise 5.7-6.0 -> 3.0-3.5 (-45 %), spatial gradient 9.8-10.4 ->
7.9-8.4, at the same 44 fps. A heavy stacker is not needed and was worse (smear).

Run on the goggles, binaries in `/tmp/wo`, VTX on 5917 MHz:

```sh
./avlive 0x8888c862 -1 600        # 10 minutes on the goggles' screen; Ctrl-C restores the registers
```

PC preview: `avpreview.py GSSH 8765`, where `GSSH` is a script that runs its arguments as a command on the
goggles over SSH (for example `ssh root@192.168.3.100 "$@"`).

## Raw I/Q receiver (AR8030 family; not the AR9201)

See [analysis/ar9201-analog-iq.md](../../analysis/ar9201-analog-iq.md) for the
AR8030 -> AR9201 register mapping and the negative hardware result. On an AR8030
board (or to re-test any candidate tap on other hardware):

```sh
./iqrecv probe --freq 5914 --slot 10.5 --ms 2000     # find the tap (read-only)
./iqrecv live --tap 0x4a8:A --freq 5914 --slot 10.5 --fb --seconds 300
./iqrecv rec /tmp/iq.bin --tap 0x4a8:A --freq 5914 --seconds 10
```

On the PC:

```sh
./iqtest test                          # self-test: colour bars through the whole chain
./iqtest dec /tmp/iq.bin /tmp/f.ppm    # decode a capture
./iqtest dec /tmp/iq.bin /tmp/f%03d.ppm  # one PPM per field
```

Safety: `avlive` writes only the receive LO slot (`0x0d8`) and two frame
durations (`0x0a0`, `0x0a4`), all in RAM, and restores them on exit; `iqrecv`
writes the same three. A power-cycle also restores everything. Never write
`0x040`–`0x05f` (halts the frame engine) or a receive-slot duration above
`0x8000` (freezes it); both need a power-cycle.
