# iqprobe — read-only hunt for an I/Q sample tap

Looks for a baseband register that holds the radio's newest filtered I/Q
sample, the way the AR8030 does (see `analysis/rtos-iq-hunt.md`, "Sample-tap
hypothesis"). It **never writes a register**: `/dev/mem` is mapped read-only
and only `0x60680000`–`0x60680fff` can be mapped at all. The SPI block at
`0x60681000` is excluded because reading its data register pops the RF
readback FIFO.

Status: first hardware sweep done (`0x600`–`0xfff`, no VTX linked): no
sample-rate register, no hangs, ~3.9 M reads/s, and **`0x800`–`0xfff` turned
out to mirror `0x000`–`0x7ff`**. See `analysis/rtos-iq-hunt.md`. The default
range is now the whole real block, `0x60680000`–`0x606807ff`.

## Risk

Reading an unknown MMIO word can, on some SoCs, hang the bus or clear a
read-to-clear status bit the RTOS depends on. On the AR8030 some reads crashed
the radio. Expect, at worst, a hang that needs a power cycle. Nothing is
written to flash or registers. Results go to the SD card (`/record`) so the
crash journal can be fsync'd per word without wearing `/local`.

Recommended: UART console attached, fan on, no OTA or flash write in progress.

## 1. Sweep (the plugin's default action)

```sh
pluginctl start iqprobe          # or from the mod menu / web UI
pluginctl logs iqprobe 60
```

or directly:

```sh
/local/plugins/iqprobe/bin/iqprobe sweep \
    --from 0x60680000 --to 0x60680800 --reads 256 --out /record/iqprobe/sweep-linked.tsv
```

Each word is read `--reads` times back to back. The TSV records first/min/max
value, how many times it changed, the OR of toggled bits, ns per read, the
change rate, and a flag:

| flag | meaning |
|---|---|
| `LIVE` | changes at ≥ 1 MHz: sample-rate candidate |
| `slow` | changes, but at AGC/status cadence |
| `-` | constant during the reads |
| `HANG` | the device hung on this word in an earlier run; skipped |

**If the goggles hang:** power-cycle and start the same sweep again with the
same `--out`. The journal (`<out>.cursor`) names the word that was being
read; it is written as `HANG` and the sweep resumes after it. A finished file
is never re-swept, so use a new `--out` (or `IQPROBE_TAG`) for each new run.

Reading `0x000`–`0x5ff` in a loop can consume read-to-clear status bits the
RTOS interrupt handler expects (`0x000`, `0x344`). Worst expected effect: a
dropped slot or a link glitch while the sweep passes those words.

Run it twice: once with **no VTX** (`IQPROBE_TAG=idle`), once with a **VTX
linked** (`IQPROBE_TAG=linked`). A tap should only come alive when the
receiver is running.

Overrides for the plugin action go in `/record/iqprobe/iqprobe.env` on the SD
card (easiest: edit it on the PC) or `/local/plugins/.data/iqprobe/iqprobe.env`:

```sh
IQPROBE_FROM=0x60680000      # default: the whole 2 KiB block
IQPROBE_TO=0x60680800
IQPROBE_TAG=linked           # results: sweep-60680000-60680800-linked.tsv
IQPROBE_READS=1024
IQPROBE_WIDTH=32             # the AR8030 chain-B tap needed a 32-bit read
```

## 2. Rank the candidates (on the PC)

```sh
tools/iqprobe_analyze.py sweep sweep-60680000-60680800-linked.tsv
```

A tap changes between back-to-back reads **and** toggles many bits in both
bytes of a 16-bit half (8-bit I low, 8-bit Q high on the AR8030). Rows with an
I/Q-score of 5/8 or more are marked `candidate tap`.

## 3. Capture a candidate

```sh
/local/plugins/iqprobe/bin/iqprobe capture 0x60680XXX \
    --width 32 --n 4194304 --out /record/iqprobe/cand.iqp
```

The capture is pinned to the last CPU (`--cpu` to change), memory-locked, and
stamped with `CLOCK_MONOTONIC` every 256 reads so preemption gaps are visible.
`--rt` runs it `SCHED_FIFO` (keep captures short; three Linux cores share the
UI). At 32-bit, 4 Mi reads is 16 MiB of RAM; the maximum is 16 Mi reads.

```sh
tools/iqprobe_analyze.py capture cand.iqp --spectrum cand.csv
```

The analyser reports the read rate, preemption gaps and, per 16-bit half, the
I/Q statistics (zero mean, similar I/Q spread, kurtosis near 3 for noise, weak
I/Q correlation) and an averaged spectrum (numpy). It rejects static words and
counters.

**The deciding test:** a CW source (signal generator, or a VTX on a dummy
load / low power) at a known offset from the receive channel. A tap shows a
peak at that offset that moves when the source moves.

Narrowing the channel makes slow reads meaningful: `rtcmd bb_recfg_cmd
<slot_bw>` selects 1.25–40 MHz (see `analysis/baseband-cli.md`). That is a
write through the RTOS, not through this tool; do it deliberately.

## Build

```sh
cd src && make CC=work/toolchains/arm-linux-musleabihf-cross/bin/arm-linux-musleabihf-gcc
```

Host test (native build, fake register file, no device):

```sh
tools/iqprobe-test.sh
```
