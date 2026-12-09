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

## 4. Spectrum — read the RF energy detector (the realistic partial win)

Raw complex I/Q is not CPU-visible on this hardware (confirmed: MMIO scan, two
sweeps, the `iqflip` write experiment, and the decoded-packet SRAM). But the
baseband's sweep energy-detector result **is** a readable word: `0x60680528`,
byte-swapped 24-bit, ~15–29 kHz update, confirmed to behave like energy, not a
counter (`BB_SweepSkyEnergy` / `freq_sweep_isr`; see
`analysis/rtos-iq-hunt.md`). `spectrum` mode samples it per dwell and snapshots
the sweep-state registers so each row carries the firmware's channel context:

```sh
/local/plugins/iqprobe/bin/iqprobe spectrum \
    --reg 0x60680528 --dwell-ms 20 --secs 30 --out /record/iqprobe/spectrum.tsv
```

Strictly read-only (same fence as `sweep`; no RF containment needed). To turn
the time series into a power-vs-frequency spectrum, let the goggles scan
(unbound / searching) or point them at a known VTX, so the radio visits several
channels while sampling. Analyse on the PC:

```sh
tools/iqspectrum_analyze.py spectrum.tsv
```

It prints the energy update rate, the dB span, which state registers vary (a
candidate current-channel index), and — if one varies — mean energy binned by
it (the spectrum). dB is relative; the baseband's true dBm is a separate
calibration table. Plugin mode: `IQPROBE_MODE=spectrum` (env
`IQPROBE_SPEC_REG`, `IQPROBE_SPEC_DWELL_MS`, `IQPROBE_SPEC_SECS`).

**Validation still needed on hardware:** confirm `0x60680528` tracks a real
signal by putting a known transmitter on a known channel and checking the
binned energy peaks there.

## Build

```sh
cd src && make CC=work/toolchains/arm-linux-musleabihf-cross/bin/arm-linux-musleabihf-gcc
```

Host test (native build, fake register file, no device):

```sh
tools/iqprobe-test.sh
```

---

# iqflip — controlled register-write experiment (separate binary)

`iqprobe` only reads, and found no sample tap. `iqflip` is the next step and
the opposite: it **writes** baseband registers, one undocumented bit at a
time, looking for a hidden mode that routes raw samples to a buffer the CPU
can read (the way the AR8003's tap exists but is unused). It is a separate
binary so `iqprobe`'s read-only guarantee is never in doubt.

**This can change what the radio emits. Only run it with the antenna ports on
a dummy load or in a shielded setup, and never near other receivers.** The
tool refuses to write unless `--i-have-rf-containment` is given.

## Fences

- Writes **only** words 0x60680000–0x606807ff (the real 2 KiB block; the SPI
  controller and everything else are not writable).
- Writes **only** words whose tier in `flip-allow.tsv` is in `--tiers`. A
  `deny` word — any register a transmit, power, FEM, LNA, RF-chip, reset or
  DMA-base function touches — is never written. The list is generated from the
  RTOS image by `tools/iqprobe_allowlist.py` (rx=9, other=18, unref=377,
  deny=108 on 39.44.18).
- Every write is **journalled to the SD card before the write and restored
  immediately after** the observation window. If a flip hangs the goggles,
  power-cycle and run `iqflip restore` (or start the plugin with
  `IQPROBE_MODE=restore`) to replay the journal and undo the latched value.

## Use

```sh
iqflip plan                              # show the allowlist, write nothing
iqflip run --tiers unref --i-have-rf-containment     # safest first pass
iqflip run --tiers unref,other --i-have-rf-containment
iqflip run --only 0x60680278 --set-bits 0x20 --i-have-rf-containment
iqflip restore                           # undo a left-over write after a hang
```

For each flip it watches the three DDR buffers (0x30140000 / 0x30170000 /
0x301b0000), the RX packet SRAM (0x60648000) and every baseband register, and
logs a `HIT` when one starts changing far above the ~1 kHz status cadence.
Results go to `/record/iqprobe/flip.log`. Follow up a hit with
`iqprobe capture <addr>` (or a DDR dump) to confirm it looks like I/Q.

Run from the plugin by setting in `/record/iqprobe/iqprobe.env`:

```sh
IQPROBE_MODE=flip            # default is sweep
IQPROBE_TIERS=unref          # unref | unref,other | unref,other,rx
IQPROBE_RF_CONTAINED=1        # you confirm dummy-load / shielded; required
```

Host test (native, fake hidden-mux bit, no device): `tools/iqflip-test.sh`.
