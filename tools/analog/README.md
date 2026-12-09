# Analog FM receiver (alpha)

Greyscale analog FPV video from the goggles' own Artosyn radio, without any added hardware.
Start here: [docs/analog.md](../../docs/analog.md). Research log: [analysis/rtos-iq-hunt.md](../../analysis/rtos-iq-hunt.md).

| File | Runs on | What it does |
|---|---|---|
| `avlive.c` | goggles | the receiver: captures the gain loop, locks to NTSC timing, draws on the goggles' screen |
| `avpreview.py` | PC | starts `avlive` over SSH and serves its picture as an MJPEG page (`http://localhost:8765/`) |
| `bbw.c` | goggles | read/write one baseband register (refuses `0x040`–`0x05f`, `0x1f8`, `>= 0x800`) |
| `bbsweep.c` | goggles | bit and field sweep of baseband 0x100-0x1ff, measuring the gain loop's update rate (see the hunt log for hazards) |
| `chainph.c` | goggles | timing of each RX chain's gain updates relative to chain 0, before and after brief loop pauses |
| `memprobe.c` | goggles | read-only address-map probe, one forked reader per address |
| `gwatch.sh` | PC | ping watchdog: desktop alert + sound when the goggles stop answering, and when they return |

Build (ARM, static musl): `make` (set `CC=` to your `arm-linux-musleabihf-gcc`).

Run (root shell on the goggles, binaries in `/tmp/wo`, VTX on 5917 MHz):

```sh
./avlive 0x8888c862 -1 600        # 10 minutes on the goggles' screen; Ctrl-C restores the registers
```

PC preview: `avpreview.py GSSH 8765`, where `GSSH` is a script that runs its arguments as a command on the
goggles over SSH (for example `ssh root@192.168.3.100 "$@"`).

Safety: `avlive` writes only the receive LO slot (`0x0d8`) and two frame durations (`0x0a0`, `0x0a4`), all in
RAM, and restores them on exit. A power-cycle also restores everything. Never write `0x040`–`0x05f` (halts the
frame engine) or a receive-slot duration above `0x8000` (freezes it); both need a power-cycle.
