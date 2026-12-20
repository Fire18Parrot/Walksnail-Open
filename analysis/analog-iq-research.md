# Analog video and raw I/Q on the V1 goggles: research summary (2026-12)

Goal: good-quality, colour, low-latency analog FPV video on the Avatar V1 goggles
(AR9201 + two RF8003S) from a 5.8 GHz analog VTX (R8, 5917 MHz). That needs a
receive data path far richer than what the goggles currently show, ideally raw
I/Q samples.

This page summarises a full day of hardware experiments (2026-12-19) on top of
the earlier work in `ar9201-analog-iq.md`, `analog-live-quality.md`,
`rtos-iq-hunt.md`, `rf-signal-chain.md`, `rf-reassessment.md` and
`receive-path.md`. The detailed log, section by section with every value, is
`analog-iq-research-log.md`. Tools are in `research/iq-2026-12-19/`; the AR8030
comparison is `ar8030-tap-vs-ar9201.md`.

Labels: **[C]** confirmed on hardware, **[D]** from the RTOS decompile or vendor
files, **[I]** inferred.

## Bottom line

- **No software route to raw I/Q or a higher-rate receive signal exists on the
  V1 goggles.** Every reachable stage was tested and closed.
- **The only CPU-visible signal that follows an analog carrier is the
  gain-control loop:** four gain indices (`0x60680408` byte 3, `0x6068040c`
  bytes 1 and 3, `0x60680410` byte 1). Limits:
  - **Rate:** one update per ~5.2–5.5 µs in a receive burst (≤195 k/s), the
    same cycle on all four chains [C].
  - **Bandwidth:** about 100 kHz, i.e. roughly 12 independent samples per video
    line [C].
  - **No phase:** greyscale only, no colour [C].
  - **Duty:** the radio receives only ~57–68 % of the time when healthy [C].
- **`avlive` (greyscale, ~12 cells per line) is therefore the ceiling in
  software.** It works when the radio is tuned, which needs a baseband restart
  before it starts (now in the analog launcher, see "Fixes").
- The RX ADCs are inside the AR9201 (three I/Q pairs, per the clock-gate DT)
  [D]. Samples never cross a pad, and no on-chip agent captures them.

## The receive chain, and where each stage was closed

```
antenna → RF8003S ×2 (LNA, mixer, filter) → analog I/Q → AR9201 ADCs (internal)
        → AGC / gain loop ──────────────► gain indices 0x408–0x410  (only live signal)
        → OFDM demod → equalizer → de-interleave buffer (SRAM) → LDPC/HARQ → video
```

| Stage | What was tried | Result |
|---|---|---|
| RF chips (RF8003S, SPI) | Register reads at 3.7k/s; every bit of all 124 non-LO registers on both chips, paced, ~2,000 trials | Only 0x3e/0x3f change (gain state). No test/monitor mode. ~100 of 124 registers are rewritten by calibration within 150 ms [C] |
| Per-chip LO (dual-LO discriminator) | Direct SPI writes; BB 0x0c0 bits 24, 19:18; 0x190 single-tone recipe; 0x1a8 | The BB hardware pushes the slot LO word into both chips; writes are overwritten in <0.3 s. The sequencer is software; only halting the BB (0x000 bit 0) stops pushes [C][D] |
| Per-chip filter | RF 0x11/0x12, 0x6a/0x6b on one chip | Reverts within ~1.5 s; no pair effect [C] |
| ADC → memory | AXI DMA `0x60620000` handshake scan (SRC_PER 0–15); DMA tripwires on unused BB bases 0x35c/0x364 with every page-3 bit flipped | No baseband block drives a DMA request line; no writes ever [C] |
| Gain loop speed | BB clock divider `0x606320b8` (200 = stock … 40 = 5×) | Loop runs faster but re-reads the same samples: the line tone time-compresses by the clock ratio. No new information [C] |
| Bandwidth modes | 40 MHz mode (`slot_bw` 5), with and without the divider; tone sweeps ±44 MHz | Destroys the envelope signal; no extra real samples [C] |
| Every BB register | `xscan`: 8192 interleaved reads of all 512 words, every byte | Only the four gain fields change fast [C] |
| Power/SNR words 0x470–0x4ac | Held 0x230 bit 7 clear/set | Always zero: per-burst digital decode stats, zero with an analog source by design [C][D] |
| Gain-loop setup (0x120, 0x124, 0x1a8, 0x1ac, 0x1a4) | Value steps | 0x124 low byte 0x90 freezes the loop; 0x120 init value gives 2.2× updates but it's threshold dithering, worse picture [C] |
| Chain routing 0x1fc | Bit 20 / bits 24–25 | Bit 20 clear makes c2 live (+1.8× updates), but samples are correlated; avlive detail 5–8 % lower [C] |
| Equalizer bypass | Paced single-bit sweep of BB 0x100–0x3fc with a black-frame carrier and a spectral-line metric; ~5,000 trials | No bypass. 0x2b8/0x2bc fields are a pilot/cell-selection mode [C] |
| De-interleave buffer (0x30170000, 288×192 cells) | Order-free phase coherence; refresh timing | Cells are equalized and normalised one by one (a tone doesn't survive). Refreshes only a few times per second (~3 ms of signal each) [C] |
| Other SRAM | 0x30140000–0x301cffff survey | Only the three post-equalizer buffers: TX interleaver (0x01c), RX de-interleaver (0x308), HARQ LLRs (0x340) [C][D] |
| Latched detector block 0x51c–0x59c | Captured per search attempt | Correlator/energy profile and flags, once per ~7 ms. Not samples [C] |
| `0x370` bit 0 ("capture"?) | Retried with bases redirected, radio stopped, short pulses | Freezes the SoC within 1–5 ms while the radio runs; no buffer writes. Never set it [C] |
| MON_OUT monitor bus | Muxed onto pads; GPIO/UART readback; UART5 loopback control | A peripheral sees a pad only while the pad is in that peripheral's function. MON_OUT cannot be read on-chip [C] |
| SAR ADCs | ch-3 at `0x60632018/0x60632164`; BB 0x380–0x39c | Housekeeping (power/thermal), values 0–5. Not RF [C] |
| Switched-off blocks | Gate controller `0x60630000`; reads of 0x60636000, 0x60260000 | Still hang with every safe gate on; the radio firmware never references them [C][D] |
| CEVA DSP, second radio | Strings, DT, SDIO | DSP is camera-only (CNN weights); the AP6256 Wi-Fi isn't fitted [C] |
| RTOS test modes | 46 CLI commands, golden mode, `ce_crt_config`, `path_test`, `sram_dump` | Channel evaluation, production test, decoder selector; `sram_dump` has no consumer. No RX IQ/ADC/FFT capture anywhere [D] |
| Cortex-M7 | DT, dmesg, remoteproc, RTOS | Not used on this product; nothing boots it. It's an ordinary bus master on the same interconnect, with no private radio path [C][D] |
| AR8030 sample tap (AnalogAscention) | Compared register maps | The AR8030 tap lives in page 0xe of a 4 KiB BB window; the AR9201 window is 2 KiB and no register behaves like it [C] |

## Facts worth keeping

- **Chain → chip map** [C]: RF chip select 5 = chains {c0, c2}; select 7 =
  {c1, c3}. (An earlier {c0,c1}/{c2,c3} pairing came from the 0x1fc routing.)
- **RF SPI** [C]: DW SSI at `0x60681000`; chip select in BB `0x000[10:8]` (5
  or 7; idle 2 = hardware-owned). Read: bytes 0, reg<<1, reg<<1, value in the
  third RX byte. Write: 0x80, reg<<1, value. Reads can collide with hardware
  LO pushes.
- **LO slots** [C][D]: 0x0d0 = broadcast frequency, 0x0d4 = hop, 0x0d8+4i = RX,
  0x0e8+4i = TX, 0x0f8 = RF ops; 0x4f = unused placeholder. LO word: int =
  byte 0, frac = 24-bit byte-swapped. RF regs 0x6c–0x6f mirror it.
- **`slot_bw` enum** (from `bb_factory_cfg.json`) [D]: 0 = 1.25, 1 = 2.5,
  2 = 5, 3 = 10, 4 = 20 (stock), 5 = 40 MHz.
- **Baseband clock divider** `0x606320b8` (stock 0xC8) [C]: frame and gain-loop
  period are proportional to it. RAM-only; restore with
  `devmem 0x606320b8 32 0xc8`.
- **Gate controller** is `0x60630000` (`clock_gate` DT node), not `0x60400000`.
- Possible front-end gain bit [C]: chip 7 RF reg 0x61 0x02→0x06 lowers c1/c3
  gain by ~10–20 steps, with more updates and equal-to-slightly-better line
  SNR. It only feeds the same gain loop a little better.

## Fixes that came out of it

- **avlive must start on a freshly restarted baseband** [C]. After heavy register
  experiments the LO pin stops reaching the chips and the radio runs untuned
  (the picture is then leakage, the same at any frequency). One
  `rtcmd stop_bb; sleep 1; rtcmd start_bb` before avlive fixes it. Normal use
  doesn't degrade (duty 0.62–0.68 over 15 minutes and after avlive).
  The analog plugin's `start.sh`
  (`plugin-layer/overlay/plugins/examples/analog/start.sh`, same as installed on
  the test goggles) now does this (opt out with `ANALOG_NO_BBRESTART=1`);
  default pin 5928.0 MHz (`0xcdcccc62`). `/record/analog/args.txt` still
  overrides the pin.
- **Confirms `docs/analog.md`, with a caveat**: when tuned, the picture is slope
  detection on the channel-filter edge (best at 5928 upper edge or 5907 lower
  edge for R8). An untuned radio also shows a picture on the bench, from
  leakage, which is easy to mistake for a working setup; it doesn't work at
  range.
- **Correction to `rtos-iq-hunt.md`**: the ~5.3 µs AGC period isn't fixed
  silicon; it scales with `0x606320b8`. It still gives no extra information.

## Safety list (things that hang or break the radio)

| Action | Effect |
|---|---|
| BB `0x370` bit 0 for ≥5 ms with the radio running | SoC freeze, power cycle |
| BB `0x1f8` bit 6, `0x070` bit 6/7, `0x074` bit 8 | Gain loop dead until power-off |
| BB `0x104` bit 0/1 | Loop stops while set |
| BB `0x000` bits 0 and 3 | Halts the baseband |
| Repointing BB `0x308`, `0x340`, `0x01c` | DMA targets of the decoder |
| Gate `0x60630034` ("eMMC") | Kills the SD host |
| Reading `0x60636000+`, `0x60260000`, `0x60620038` | Bus hang |
| Touching frame registers <3 s after `rtcmd start_bb` | Hang (twice) |
| RF regs 0x65–0x67, 0x2a | TX power; avoid |
| Detached sweep scripts | Stop by PID, driver first; `pkill -f` missed the busybox driver once |

## Tools (`research/iq-2026-12-19/`)

On-device sources (`goggles/src/`, static musl ARM, built with
`zig cc -target arm-linux-musleabihf -mcpu=cortex_a7 -O2 -static`):

| Tool | Purpose |
|---|---|
| `wo.c` | Multi-tool (no libc): register hunts, `gcap`/`ccap` gain captures, `msnap`, `xscan`, `dmascan`, `fper`/`gper` timing |
| `avlive.c` | Gain-loop analog video receiver; this copy adds tuning by channel, band scan, edge calibration, runtime PAL/NTSC, `-DW=` grid width and `AVLIVE_*` env knobs (`avlive.c.pre-native` = the previous version; `tools/analog/avlive.c` is the older baseline) |
| `rfspi.c` | RF8003S SPI read/write/trace and LO dump |
| `rfsweep.c`, `rfhold.c` | Paced RF register bit sweep; hold a value during a capture |
| `eqtone.c`, `eqtone2.c` | Paced BB bit sweeps with tone and gain-rate metrics |
| `pinlo.c`, `pinlo2.c` | Hold one or several LO slots |
| `chact.c`, `pwr.c`, `latch.c`, `memsnap.c`, `decon.c`, `pulse370.c` | Chain activity, power words, latch block, SRAM snapshots, decoder, 0x370 pulse |

`wo.c` is built bare-metal by `goggles/build-wo.sh`. Scripts
(`goggles/scripts/*.sh`) drive each experiment, served to the goggles over HTTP
and run from `/tmp/wo`; host analysis (`host/*.py`):
`chansnr_cc.py` (line-harmonic SNR per chain), `avframes.py` (picture noise,
detail, contrast), `rfsweep_an.py`, `combine_cc.py`, `snapdiff.py`,
`linesnr_gc.py`, `linefold_gc.py`, `vidsnr_gc.py`, `cfoscore.py`, `padmux.py`,
plus `uart.py`/`uartrun.py` (UART console) and `tftprx.py` (TFTP receiver, the
goggles have no `nc`).

`native-analog-requirements.md` is the feature list for a native analog mode
(parked; the rate work came first). `patches/` holds the launcher fix as a diff.

Vendor data (RTOS image and decompile, `bb_factory_cfg.json`, which holds
device MAC addresses) and the raw capture logs stay out of git. The UART login
helper isn't included.
