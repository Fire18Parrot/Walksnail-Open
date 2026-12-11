# AR9201 raw-I/Q analog receiver, from the AR8030 blueprint

Date: 2026-12-11. Status: **ruled out on hardware the same day.** The decoder and
bring-up tooling work (they are tested offline and on the goggles), but the AR9201
does not expose the AR8030's sample tap: `iqrecv probe` found no sample-rate word
anywhere in the baseband register file. Section 4 has the measurements. The map in
sections 2–3 is kept because the kinship evidence is real and the negative is only
meaningful against it; the conclusion is in section 4.

**Consequence:** the goggles' only software route to analog video is the AGC
gain-index path (`avlive`, ~100 kHz, greyscale). The AR8030's raw-I/Q receiver does
not port to this chip.

Tags as elsewhere: **[C]** confirmed, **[I]** inferred, **[S]** speculative.

## 1. Why the AR8030 matters

The artosyn AR8030 (Caddx Ascent, ArtLynk P1/VRX/SteadyDigital) and the AR9201
(Avatar HD goggles V1, Avatar VTX) are the same radio family: a fixed-function
OFDM PHY with a small CPU, and the same vendor code base. Two consequences:

- **The AR8030 has a raw sample tap.** [AnalogAscention](https://github.com/gehee/AnalogAscention)
  receives analog FM FPV video, with colour, on an AR8030 by reading the
  *post-resampler* taps: chain A in `BB+0xe78` low 16 bits, chain B in
  `BB+0xe74` high 16 bits, 8-bit I/Q each, 11.2/22.4/44.8 MS/s depending on the
  channel-filter code in the receive user word. It runs the stock measurement
  step, tunes it, polls the taps at 8.6 M reads/s (CPU) or 16.2 M (AHB DMA) and
  demodulates in software. This is the only route to a full-resolution, colour
  picture: the AGC gain-index route (`avlive`) is limited to ~100 kHz, no colour.
- **The AR9201 firmware is the same code base.** `a7_rtos` contains the same
  functions by name (`phy_sys_config_update_slot_bw`, `phy_slot_rx_time`,
  `phy_fs_start`, `BB_SweepSkyEnergy`, `rf8003s_init`, …), and its register
  writing is the AR8030 logic with a different map.

So the question is not "can this be done?" but "where did the AR9201 put the
register file?".

## 2. The register mapping [I, strong]

### 2.1 Per-user receive words

`FUN_8a078950` in `a7_rtos` (called from `phy_sys_config_update_slot_bw`) walks
`0x150, 0x158, 0x160, 0x168` and writes bits 26:24 of each with the bandwidth
code. The same field at `0x170..0x188` is written on the same path, and
`br_bw` writes `0x188[26:24]`. That is **12 user words with an 8-byte stride,
`0x150 + 8k`** — the same array shape as the AR8030's per-user words at
`0x9a0 + 8k` (`Open8030/src/rf_device.c`, `field(0x9e00803, code)` = user 8's
bandwidth, `0x9e0[10:8]`).

| | AR8030 | AR9201 |
|---|---|---|
| user receive words | `0x9a0 + 8k`, k = 0..11 | `0x150 + 8k`, k = 0..11 |
| bandwidth field | `[10:8]`, codes 0..5 | `[26:24]`, codes 0..5 |
| receiver bandwidth word | `0x9e0` (user 8) | `0x190` (user 8) |

The field *position* differs, so this is a re-pack, not a shift: the AR9201 map
is not the AR8030 map moved by a constant.

### 2.2 The status / tap bank

The AR8030's taps are not in the user-word array; they sit in the `0xe00`
status bank next to the LNA state, the step/command status and a 100 MHz frame
timer. On the AR9201 the only live bank in the 2 KiB block is `0x460`–`0x4f0`
(`analysis/rtos-iq-hunt.md`, `tools/analog/bbrate.c`): all-zero during a plain
search, per-frame-attempt results during a decode, `0x464` counts, and the RTOS
reads `0x4c0` as a timing word. Matching that bank to the AR8030 status bank
gives one consistent offset, **AR8030 = AR9201 + 0x9d0** — the same offset that
was independently confirmed for the shared `0xc10`–`0xccf` sub-block
(`ar8030-kinship.md`: 30 of 48 default words match exactly, next-best offset 1
hit):

| AR8030 | AR9201 | what |
|---|---|---|
| `0xe30` | `0x460` | per-chain LNA state after the gain step |
| `0xe34` | `0x464` | status/counter (counts per attempt on the 9201 too) |
| `0xe6c` | `0x49c` | step/command status |
| `0xe74` hi | `0x4a4` hi | **sample tap, chain B** |
| `0xe78` lo | `0x4a8` lo | **sample tap, chain A** |
| `0xe90` | `0x4c0` | frame timer |

Two of these are direct hits in the live data (the 0x460 bank is the only live
bank; 0x464 is a counter; 0x4c0 is read by the RTOS on the frame path). The taps
themselves are the part that has to be checked on hardware.

### 2.3 Why the earlier sweeps found nothing

- The `iqprobe watch` sweeps and the `bbrate` pass looked for **always-live**
  words while the radio was searching. On the AR8030 the tap only moves while a
  receive step runs, and it is read as a 16-bit half; a 32-bit read of `0xe76`
  returns the wrong chain. The AR9201's search step may not run the resampler.
- The `tapscan` run during a stretched SWEEP read 512 words per pass, but the
  SWEEP entry is the *frequency sweep* (energy scan), not the wideband receive
  step the AR8030 uses for analog. If the tap is gated to a receive step with a
  wide channel filter, that experiment did not cover it.
- `0x4a4`/`0x4a8` are not touched by any `a7_rtos` code (not in
  `work/rtos_mmio_map.tsv`), which is what a debug/observation register looks
  like.

## 3. The software

| File | Runs on | What |
|---|---|---|
| `iqlib.h` | either | FM discriminator → sync slicer → line/frame timing → NTSC colour decode |
| `iqtest.c` | PC | synthesises NTSC colour bars + FM + 8-bit I/Q, decodes them, scores the result; also decodes/replays a capture |
| `iqrecv.c` | goggles | `probe` (find the tap), `live` (decode on the goggles' screen), `rec` (raw capture for the PC) |

The decoder samples each line at 768 fixed offsets from its own sync edge, so it
does not track the tap rate; chroma is demodulated against that line's burst
phase, so sample-clock offset does not turn the hue. `iqtest test` checks the
whole chain against 75 % colour bars (NTSC, 1H comb, colour from the burst):

```
fs 22.4 MHz  RMSE 17/255     fs 16 MHz  RMSE 10/255     fs 11.2 MHz  RMSE  9/255
```

11.2 MS/s is the practical floor: the whole FM band has to fit in ±fs/2, and the
3.58 MHz chroma needs the low-pass above it. The A7 CPU loop should reach
8–20 M reads/s; below ~11 M/s the picture is monochrome (and `iqrecv` says so).

## 4. Hardware result (2026-12-11, goggles connected): no tap [C]

Run against a live analog VTX (5917 MHz; the AGC receiver `avlive` was locked at
15734.55 Hz / 45 fps on the same signal). `iqrecv probe` first pinned the receive
LO 3 MHz below the carrier and stretched the RX slot, then:

| check | result |
|---|---|
| `0x4a8`, `0x4a4` (AR8030 0xe78/0xe74 - 0x9d0) | read at 3.6–4.0 M reads/s, **constant `0x00000000` over 2 s**, 0 % change |
| `0x628`, `0x624` (the 0x850 shift) | same, constant 0 |
| whole block `0x000`–`0x7fc`, 4096 passes (145 µs/pass) | only live words: `0x40c` 79 %, `0x408` 79 %, `0x410` 70 % and mirrors `0x608/0x60c/0x610` — the AGC, nothing at sample rate |
| `0x460`, `0x464`, `0x49c`, `0x4a0`–`0x4c0` | **all `0x00000000`** even with the LO on the carrier (the AR8030 status bank carries a free-running timer, so this bank is not its counterpart) |
| other live SoC blocks `0x60600000`/`0x60608000`/`0x60609000` | `0x60600014` and `0x6060001c` change on every read but are an ADC/counter (Q byte pinned near 0x85, small value range), the rest are slow status |

Repeated with the LO on the carrier (5917) and off it (5914), and with the frame
stretched to 88 % receive duty: identical. A live tap would change on every read
regardless of signal, as `0x408` does.

So the regression that mattered — the AR8030's tap registers — is not present in
the AR9201's CPU-visible baseband block, and the offset-0x9d0 mapping of the status
bank is wrong (that bank reads 0, while the AR8030's never would: it holds a 100 MHz
timer). The earlier `iqprobe`/`tapscan`/`bbrate` negatives were right.

## 4b. Custom-RTOS attempt (2026-12-11, live patch): also negative

The A7 RTOS is replaceable in RAM (checksum-only), and the repo's `rtos-sdk` can load C into the
*running* RTOS through `rtcmd` with no reboot. A live command `sdk_tapsw` was written for this:

- freeze the firmware for one trial, pin the LO on the analog VTX,
- flip **one bit** of one baseband word (frame program, LO slot, reset bits and the documented
  gain-loop killers refused),
- watch the whole 2 KiB block over a full 7 ms frame (three passes, 3 ms apart) and flag any
  word that changes on **every** pass (a sample-rate register changes on every read),
- restore and repeat.

Pages `0x104`–`0x1fc`, `0x204`–`0x2fc` and `0x304`–`0x3fc` were swept (every bit, ~6,000 trials).
The only words that ever became live were the known step/status counters (`0x404`, `0x45c`,
`0x470`–`0x548`, and their `+0x200` mirrors) with small, structured values — counters and step
results, not samples. The AR8030 tap addresses (`0x4a4`/`0x4a8`) never changed in any trial.

So the negative is not "the stock firmware wouldn't let us": with the firmware under our control
there is still no register that carries the ADC stream. The read port is not in this silicon.

## 4c. Can any detector be made faster? (2026-12-11, hardware)

Three last internal levers, all measured on the live goggles:

| lever | result |
|---|---|
| sweep **energy** detector (`0x528`), step duration `0xb0` shortened | the word changes **once per 7 ms frame** (4 changes in 30 ms); shortening `0xb0`/`0xb4` stops it. It is a per-frame scan result, not a detector. |
| AGC "mirror" words `0x608`/`0x60c` (values differ from `0x408`/`0x40c`) | they change at **exactly the same instants** (median offset 0.00 µs, union 64 k/s vs 52 k/s each). No extra samples. |
| SoC clock field `0x60630008[1:0]` (the only clock field that affects the gain loop) | stock code 2 = **5.33 µs** (fastest); code 3 = 11.16 µs (half rate); codes 1 and 0 stop the loop. Never tried before (the earlier sweep went 2→1 only). |

One more candidate, tested the same day: the SoC's ADC block (`0x60600000`) has two words that change on
100 % of reads, `0x60600014` (a 16-bit value ~0x8400) and `0x6060001c` (11-bit) — a magnitude/phase-looking
pair. Captured at three LOs (5917 on the carrier, 5500 empty, 5927 at +10 MHz): **identical distributions**
(mag 33793 ± 592 with the full 0x8000–0x87ff range, phase uniform) and a white phase step on all three.
It is an SoC ADC/counter, not the radio. The same is true of every fast-changing word in the whole
accessible map: the only register that follows the signal is the AGC.

So the AGC's 256-sample / 5.33 µs window is the fastest detector in the chip, and the box
filter makes it information-limited to ~94 kHz (12 samples per line). Nothing above it exists
internally.

## 5. Bring-up procedure (kept for AR8030-family hardware)

Read `analysis/rtos-iq-hunt.md` §"Safety" first. `iqrecv` writes only `0x0d8`,
`0x0a0`, `0x0a4` and restores them.

```sh
# 1. find the tap (read-only; pins the LO, stretches the RX slot)
/tmp/wo/iqrecv probe --freq 5914 --slot 10.5 --ms 2000

# 2. if 0x4a8/0x4a4 report "TAP", look at the picture
/tmp/wo/iqrecv live --tap 0x4a8:A --freq 5914 --slot 10.5 --seconds 300 --fb

# 3. record raw I/Q and decode it on the PC if the on-screen picture is unclear
/tmp/wo/iqrecv rec /tmp/iq.bin --tap 0x4a8:A --freq 5914 --seconds 10
iqtest dec /tmp/iq.bin /tmp/frame.ppm
```

The LO goes **3 MHz below** the analog carrier (the receiver has a narrow notch
at its own LO): for a 5917 MHz VTX, `--freq 5914`. Stay inside ±fs/2: the band
is carrier ± deviation, so at 11.2 MS/s keep the deviation ≤ 2.5 MHz.

What decides it: the 15.734 kHz line tone in the FM output. `probe` reports the
line frequency per candidate; a tap is proven only by a lock at 15.7 kHz (NTSC)
or 15.6 kHz (PAL) with a burst amplitude above 0.02. Anything else is noise. On
this hardware every candidate stayed at 0 % change, so the procedure never reached
the decode step.

## 6. What is still missing

- **A raw-sample path on the AR9201.** The tap is ruled out (section 4). What is
  left would be a BB register that enables a sample path only when the *measurement*
  step runs, or a DMA request line the CPU could trigger; both would need a
  bit-sweep on live hardware with a power-cycle budget (the documented sweeps over
  the whole block found no effect on the gain loop and cost hangs).
- **Audio.** The FM audio subcarrier (5.5/6.0 MHz) is above the tap rate at
  11.2 MS/s; it needs the 22.4 MS/s mode (DMA path) and a second demodulator.
- **DMA tap reads.** The AR9201's AXI DMA (`0x60620000`) could reach the AR8030
  DMA path's 16 M reads/s; the CPU loop is enough for a first picture.
- **Latency.** AnalogAscention's engine runs three 2 GHz cores at ~85 %; the A7
  at 1–1.5 GHz has less headroom. A first version should expect 30–60 ms plus
  the panel.
