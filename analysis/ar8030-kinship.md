# AR9201 vs AR8030: shared baseband IP, and what it means for raw I/Q

> **Partly superseded.** The register comparison stands, but the sample tap it hoped for was
> ruled out on hardware: see [`ar9201-analog-iq.md`](ar9201-analog-iq.md).

Date: 2026-12-07. Prompted by the Mads Tech `#caddx-avatar-hd-ascent` thread
(zahnatom: "same architecture as the 8030 … programmable RTOS MAC and a
configurable but fixed-function PHY … WiMAX-derived, same OFDM numerology").
References cloned read-only to `work/ref-ar8030/` (AnalogAscention, Open8030,
AR8030-Decoder, ar_libre).

Tags as elsewhere: **[C]** confirmed, **[I]** inferred, **[S]** speculative.

## 1. The two basebands share at least one register sub-block [C]

Compared the AR9201 baseband dump (`work/iqprobe/sweep-60680000-60680800-idle.tsv`,
values read live on the V1) with Open8030's AR8030 baseband defaults
(`Open8030/profiles/bb_defaults.inc`, from the stock `bb_phy_basic_init`).

Searching every distinctive AR9201 value in the AR8030 table and histogramming
the address offset gives one dominant shift: **AR8030 = AR9201 + 0x9d0**
(23 hits; the next-best offset has 1). Window by window it covers exactly one
range:

| AR9201 | AR8030 | exact matches | examples |
|---|---|---|---|
| `0x240`–`0x2ff` | `0xc10`–`0xccf` | 30 of 48 words (most of the rest differ in one field) | `0xf3653153`, `0x5fa61931`, `0x1990010a`, `0x9f870444`, `0x88193150`, `0x58508335`, `0xbc40030d`, `0x42ffffff`, `0xffff9071`, `0xcc2424cc` |

A run of 10+ arbitrary 32-bit constants at the same relative spacing cannot be
chance. **[C] The AR9201 and AR8030 basebands contain the same IP sub-block
with the same default configuration.** This corrects
`rtos-iq-hunt.md` ("[C] The register layouts are not shared"): the *overall*
maps differ, but the chips share building blocks — consistent with zahnatom's
"same architecture".

Nothing else in `0x000`–`0x7ff` aligns with the AR8030 table at any offset, so
the rest of the 9201 block is laid out differently (or holds different blocks).

## 2. The AR8030's status bank has no counterpart in the 9201 block [I, strong]

On the AR8030 the sample taps live in a status bank next to other live
registers (AnalogAscention, `docs/HARDWARE.md`, `CHANGELOG.md`):

| AR8030 | meaning |
|---|---|
| `0xe30`/`0xe34` | per-chain LNA state / attenuation after the gain step |
| `0xe6c` | command/step status (trigger for captures) |
| `0xe74` hi / `0xe78` lo | **sample taps**, chain B / chain A |
| `0xe90` | **100 MHz frame timer**, resets every 17.039 ms |
| `0x970`, `0x9e0`, `0x9f8` | measurement-step hold/window, gain hint, step RX word (channel filter code in bits 10..8) |

A 100 MHz free-running timer changes on every read. **No word in the 9201's
`0x000`–`0x7ff` did** (fastest: AGC codes at `0x408`–`0x410`, ~0.12 M
changes/s). So the 9201 block does not contain the equivalent of the AR8030's
`0xe00` bank as a whole; its frame timing and any taps either live in a block
the RTOS never references, or in the AR8003 RF chips (which on the 9201 are
separate SPI devices, while the AR8030 integrates RF + baseband).

## 3. How AnalogAscention actually gets samples (relevant mechanism) [C]

- It does **not** use a capture mode. It runs the stock **measurement step**
  (the receive step the radio uses for channel energy scans), retunes it
  (5-byte PLL word, LO a few MHz below the channel), picks a channel-filter code
  (`0x9f8[10:8]`), and polls the post-resampler tap at 8.6 M reads/s (CPU) or
  16.2 M reads/s (AHB DMA, memory-to-memory from the fixed tap address).
- Tap native rates are **11.2 / 22.4 / 44.8 MS/s** — exactly the IEEE 802.16e
  (WiMAX) sample rates for 10 / 20 / 40 MHz. The AR8030's HD air format is the
  802.16e **5 MHz** profile (5.6 MS/s, FFT 512, CP 1/16, 10.9375 kHz tones,
  802.16e LDPC n=2304 rate 3/4 B; `AR8030-Decoder/docs/AR8030_Airformat.md`),
  with Artosyn's own sync, pilots, interleaver and package format.
- The 9201's bandwidth set (1.25, 2.5, 5, 10, 20, 40 MHz) is the same scalable
  OFDMA family **[I]**.

**9201 equivalent of the measurement step:** the frequency sweep
(`bb_fs_restart`, `freq_sweep_isr` @ `0x8a057764`, `BB_SweepSkyEnergy`,
energy word `0x60680528`) **[I]**. Any 9201 tap would be most active while the
sweep runs.

## 4. The earlier "no tap in the 2 KiB block" result has a real gap [I]

The two hardware sweeps read each word **4096 times in one ~1 ms window**, one
word after another, **32-bit only**. The AR8030 tap only moves while the
receive step runs; with TDD/sweep scheduling, a single 1 ms window per word can
land entirely in an idle stretch, and a 16-bit-only register can read
differently through a 32-bit access (as on the AR8030 at `0xe76`). So the
negative is strong for "a register that is always live", but not for "a
register that is live only during the receive step".

### New tool: `iqprobe watch` (built, host-tested, not yet run on hardware)

`plugin-layer/overlay/plugins/examples/iqprobe` — `iqprobe watch` reads every
word of the range **once per pass, round-robin, for N seconds**, at 8/16/32-bit
width, so every word is observed across whole frames. Per word it reports
changes, fraction of passes with a change, longest run of consecutive changing
passes, and toggled bits; `TAP?` = changes on >5 % of passes, in runs ≥ 32,
with ≥ 8 toggling bits. The first pass is journalled per word (a hang is named
and auto-skipped next run); read-to-clear `0x000` and `0x344` are skipped by
default (`--skip none` to include). Host test: a word randomized by a
background writer is flagged `TAP?` (chg_frac 0.9995), nothing else is.

Run on the goggles (read-only, plugin mode `watch`), three widths, while the
goggles search (no VTX), then again during a forced sweep:

```sh
# /record/iqprobe/iqprobe.env
IQPROBE_MODE=watch
IQPROBE_WIDTH=32        # then 16, then 8
IQPROBE_WATCH_SECS=30
IQPROBE_TAG=search
```

Results: `/record/iqprobe/watch-w<width>-<tag>.tsv`. Any `TAP?` →
`iqprobe capture <addr>` + `tools/iqprobe_analyze.py capture`, against a
known signal. No AR8030 needed; any of: an **analog 5.8 GHz VTX** on a known
channel (best: it is the target signal, and the carrier must move when the
channel changes), the Walksnail VTX's single-tone test if it has the 9201's
**`bb_cmd_singletone_dispose`**, or the RTL8821AU dongle transmitting on a
known channel via devourer. Use low power / attenuators.

If `watch` is clean at all three widths, the 2 KiB block is closed for good
and the remaining raw-I/Q places are (a) an AR8003 register over SPI
(slow, spectrum-peek only), (b) a hardware tap on the AR8003→AR9201 digital
I/Q link.

## 5. The interop question: can 9201 goggles receive an AR8030 VTX? [S → testable]

*Needs an AR8030 transmitter (e.g. a Caddx Ascent air unit), which we don't own — for whoever has one (zahnatom is getting one). Not on our critical path.*

`rf-reassessment.md` concluded a custom A7 firmware can reconfigure the 9201's
demod (bandwidth, ModCod, interleave, CP, frame structure) but not replace the
PHY. With shared IP blocks and the same numerology family, whether the 9201 can
lock to an AR8030 transmitter comes down to whether its fixed-function sync /
pilot / interleaver / LDPC options include the AR8030's. That is not decidable
from software alone. Cheapest decisive test (needs an AR8030 VTX, e.g. a Caddx
Ascent air unit):

1. AR8030 VTX transmitting on a known channel at 5 MHz.
2. 9201 goggles on that channel, bandwidth forced to 5 MHz
   (`bb_recfg_cmd slot_bw`), sweep/search running.
3. Watch for: energy at `0x60680528` (expected regardless), **then** any
   `fch_dec_isr` activity, SNR from `get_user_snr`, LDPC stats from
   `get_user_ldpc_err_rate` / `enable_ldpc_err_show`. FCH decode or a finite
   SNR on a foreign transmitter would mean the 9201's sync/FCH hardware
   recognises the AR8030 burst.
4. Negative = expected per-vendor scrambling/sync; positive = start of an
   AR8030-compatible receive mode on the goggles.

## 7. AR8003 tuning: PLL word format and where it lives [C static, live-consistent]

Static RE of `a7_rtos` (`objdump`, no decompiler):

- **`0x8a082e90` (freq → word, used by `RF8003s_CalcSweepRegTable`)**: for `f` MHz,
  `step = 60` if `f > 4000` else `30`; `N = floor(f/step)`,
  `frac = (f/step − N)·2^24`. Output bytes `[frac lo, frac mid, frac hi, N]`.
- **`RF8003xCalcRegister2Frq` (`0x8a0830ec`)**: inverse, from a 32-bit value
  `v`: `N = v & 0xff`, `frac = b1<<16 | b2<<8 | b3` (byte-swapped),
  `F = (N + frac/2^24)·60` if `N > 84` else `·30`.
- Same structure as the AR8030's PLL word (integer + 24-bit fraction,
  `Open8030/src/rf_device.c: ar_rf_pll_word`, 40 MHz ref, VCO/2^(k+1)), with a
  different reference/divider. Resolution ≈ 3.6 Hz.
- **Where: baseband registers `0x0d0`–`0x0f8`.** In the live idle dump they decode
  to **exactly** 5770.000 (`0x0d4`), 5839.000 (`0x0d8`, `0x0e8`), 5660.000 (`0x0f8`),
  5841.5 (`0x0d0`) MHz; the rest hold `0x4f` (2370 MHz, 2.4 GHz default).
  5660 / 5770 / 5839 are Walksnail channel centres, so the format and location
  are confirmed by data, not only by code. (As on the AR8030, PLL words are
  held in baseband registers and pushed to the RF chip by hardware.)
- `tools/lo_word.py` encodes/decodes; `goggles-session-runbook.md` §A is the
  live check across channels.

## 8. Energy word to dBm [C static]

`0x8a083788` reads `0x60680528`, byte-swaps it (`rev`), takes an integer
`10·log10` (`0x8a059428`, table-driven) and subtracts **144** (or **146** when the
dB value is ≤ 30): `dBm ≈ 10·log10(bswap(E)) − 144`. `tools/iqspectrum_analyze.py`
now reports dBm and bins energy by the decoded LO frequency.

## 9. Online search (2026-12-07): nothing better than the firmware

- No public AR8003/AR8003S or AR9201 datasheet, register map or SDK source.
  A repo advertising an Artosyn competition SDK (`image-amazing/Artosyn`) holds
  only links; `mh1412/Artosyn-Reverse-Engineering` covers AR8030/AR9311
  (Ascent, P1, G11), not the RF8003 registers.
- DJI's community wiki (o-gs/dji-firmware-tools, Firmware-m0900) says DJI's
  Lightbridge AR8003 had an interface "identical" to the AD9363. **Not true of
  the 9201-era RF8003S at the register level**: its map is 128 × 8-bit
  (7-bit addresses), and the init tables don't resemble AD9361 registers. So
  the Pluto/AD9361 documentation does not apply directly.

## 10. Status

| Item | State |
|---|---|
| Shared sub-block (9201 `0x240`–`0x2ff` = 8030 `0xc10`–`0xccf`) | **confirmed** (static, live values) |
| AR8030-style status bank in 9201 block | absent (no frame timer) |
| Tap in 9201 2 KiB block | ruled out for always-live; **open** for step-gated / 16-bit → `iqprobe watch` |
| AR8030 VTX → 9201 goggles | untested; procedure in §5 |
| AR8003 PLL word format + location (BB `0x0d0`–`0x0f8`) | **confirmed** statically + decodes to exact Walksnail channels; live channel-change check in runbook §A |
| Energy → dBm | formula from RTOS; analyzer updated |

## 11. Hardware results, 2026-12-07 session  [CONFIRMED]

Data: `analysis/data/session-20261207/` (capture `cap40c.iqp` stays on the SD card, 4 MB).

**A, LO words: PASS.** Two snapshots while the goggles were searching:
`0xd4` 5695.000 → 5770.000, `0xd8`/`0xe8` 5660.000 → 5839.000, `0xf8` 5660.000,
`0xd0` 5841.5, `0xdc`–`0xf4` 2370.000. Every word decodes to an exact
Walksnail channel (CH1/2/4/6) and they move between reads. The PLL format and
location in §7 are confirmed on live hardware.

**B, watch at 32/16/8 bit: no raw-I/Q tap in the 2 KiB baseband block.**
No hangs at any width (510/1020/2040 words, 30 s each, 135/273/547 µs per pass).
The only `TAP?` (32-bit, `0x6068040c` + mirror `0x6068060c`) failed the B2
capture (1 M reads at 3.75 M reads/s): each 16-bit half is `0x0N60` with
N = 0x0d..0x11, 14–17 distinct values, updates every ~5.6 µs, I/Q-likeness 0/6.
It is a per-chain level/gain-style reading for the two RX chains, not samples. The
neighbours `0x408`–`0x413` (all toggle mask `3f49`) are the same kind of value.
**Conclusion:** the AR9201 baseband register block (0x60680000–0x606807ff) is
closed for raw I/Q at all access widths. Any remaining route would have to go
through the RTOS (DMA buffers / SRAM), not through CPU-visible BB registers.
