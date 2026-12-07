# RTOS raw-IQ hunt (path 1)

Status: static analysis complete for the obvious paths; no sample-rate buffer
found. This is the working log for the "custom RTOS / undocumented IQ" route.

## Live image identity

The V1 currently boots the **39.44.18** RTOS image, not the `gnd2426` one:

| Field | Value |
|---|---|
| source | `work/gnd_extracted/a7_rtos.img` |
| partition | `/dev/mtdblock19` (`a7_rtos`, 6 MiB) |
| load/entry | `0x8a000800` |
| payload | `0x48dc4c` bytes |
| header checksum | `0x1b15c73b` |
| payload md5 | `92dfa07df57f0ad5c6c1b4b92c72255e` |

`work/a7_rtos.bin` is exactly that payload. `boot_assist` loads
`/dev/mtdblock19`; the development branch in `run.sh` can load a file instead
(`boot_assist /mnt/a7_rtos.nonsec.img ...`), so a patched image can be tested
from `/local` without writing flash.

## Repack tool

`tools/rtos_img.py` parses the OTRA header, verifies the 32-bit payload
byte-sum, extracts the payload, and repacks with a corrected checksum:

```sh
tools/rtos_img.py info   work/gnd_extracted/a7_rtos.img
tools/rtos_img.py verify work/gnd_extracted/a7_rtos.img
tools/rtos_img.py repack work/gnd_extracted/a7_rtos.img /tmp/rtos.img \
    --patch 0x100:0x00
```

A plain repack is **byte-identical** to the stock image.

## Static MMIO map

Disassembling the payload at `0x8a000800` (ARM) and tracking `movt rX,#0x6068`
plus the following load/store shows the RTOS touches only
**`0x60680000`-`0x606806a0`**:

- `0x01c` TX interleave DMA
- `0x308` RX de-interleave DMA (`0x30170000` for one mode)
- `0x340` LDPC/HARQ DMA (`0x30140000`)
- `0x37c`, `0x4b0`, `0x4dc`, `0x4e0`, `0x5cc`, `0x5d0`, `0x5dc` RX slot /
  PHY status
- `0x6a0` late control

There is **no access to `0x60680800`+ or `0x60681000`+**, and no DMA pointing
at a time-domain buffer. The `0x30140000` / `0x30170000` buffers are FEC,
interleave/de-interleave and HARQ, not samples.

`rx_slot_rdout_isr` (`0x8a0588dc`) reads slot descriptors and PHY status and
forwards decoded slots; it does not copy samples.

## Baseline hardware dump

With no VTX linked, reading 64 KiB at both DMA bases through `/dev/mem` returns
all zeroes:

```
0x30140000: 65536 bytes, nonzero 0
0x30170000: 65536 bytes, nonzero 0
```

## Next experiments

1. Repeat the DMA dump with a VTX linked. If the buffers contain smooth,
   correlated values rather than FEC-like noise, there is a sample path after
   all; if they are codeword/slot data, there is not.
2. Use the RTOS CLI (`rtcmd write_bb_reg` / `write_rf_reg`) to try test/loopback
   bits, starting with the undocumented `0x6068` pages 4-6 and the
   `0x60681000` block. Read-only first, one write at a time, power-cycle
   recovery.
3. Inspect `auxiliary_test` (`0x8a04df5c`, task handle at `0x8a4ac338`),
   `sram_dump` (`0x8a04ed7c`) and `phy_irq_debug` (`0x8a04efe4`) for a test mux
   or SRAM dump that could expose CEVA/DSP buffers.
4. Only if a candidate buffer exists, patch the RTOS: add a tiny logger or
   redirect the DMA to a known DDR page, repack with `tools/rtos_img.py`, and
   boot the image from `/local` via the development branch.

## Linked-VTX DMA dump (decisive negative)

With a Walksnail VTX powered and linked, 128 KiB snapshots of the three DDR
buffers:

| Buffer | Contents |
|---|---|
| `0x30140000` | mostly zero (117k/131k), a descriptor header at +0, ~13k bytes active, changes between snapshots — LDPC/HARQ slot data |
| `0x30170000` | 131002/131072 non-zero, **byte-identical across three snapshots seconds apart**, entropy 7.64, adjacent-sample correlation ~-0.06, most common 16-bit words `0x4fXX` — soft-decision/codeword data, not a live sample stream |
| `0x301b0000` | high entropy, changes slightly between snapshots — another FEC/interleave buffer |

A 128 KiB raw-IQ buffer at 20–40 Msps would be overwritten every 3–6 ms; the
`0x30170000` snapshot being static over seconds rules out a continuously
written I/Q stream. The `0x4fXX` bias and weak correlation match LLR/soft-bit
or codeword data, not ADC samples.

The CEVA DSPs are not loaded on the V1 (`no ceva partitions`, per
`rf-reassessment.md`), so there is no DSP-local sample buffer to dump either.

**Conclusion:** the stock RTOS exposes demodulated slots, soft bits and
energy/AGC only. Raw IQ would have to come from an undocumented AR8003/baseband
test mux that is not visible in the RTOS MMIO map or DMA setup. Path 1 cannot
proceed without finding such a mux; that is blind register experimentation, not
a known capture path.

## RTOS log channel

`/tmp/logdr` is a `SOCK_SEQPACKET` reader socket (accepts a connection, idle at
runtime), `/tmp/logdw` is `SOCK_DGRAM`, `/tmp/logd` is `SOCK_STREAM`. No RTOS
log stream was captured, so a patched image currently has no easy verification
channel; the serial console is silent after boot.

## Calibration safety and recovery

Backups taken before any register work (local only, `work/` is gitignored):

`work/backups/goggles-20261204-2333/`

| File | Contents |
|---|---|
| `bb_factory_cfg.json` | live `/local/factory/baseband/bb_factory_cfg.json` (per-device MAC/config; RF init tables identical to stock) |
| `baseband_config` | 163-byte baseband selector |
| `factory_mtd5.bin.gz` | full 2 MiB `factory` MTD partition |
| `userapp0_mtd16.bin.gz` | full live 13 MiB `userapp0` partition |
| `a7_rtos_mtd19.bin.gz` | full 6 MiB `a7_rtos` partition |
| `local_factory.tar.gz` | `/local/factory` tree |
| `SHA256SUMS.txt` | hashes of all of the above |

**OTP is the only irreversible store.** Linux `test_otp` can write chip-id,
MAC, codec/CEVA/distance fields; the RTOS symbol table has **no OTP/efuse write
path** (only a `chipid` read), so `rf_cali` cannot burn OTP by itself. Do not run
`test_otp write_*` or `bb_cfg` write paths during RF experiments.

RF calibration in the stock RTOS is either volatile registers or
`bb_factory_cfg.json` (the RTOS has `bb_cmd_file_read` / `bb_cmd_file_write`
and a `baseband/bb_factory_cfg.json` path). Recovery:

```sh
# if the JSON changed after an experiment:
cp /path/to/backup/bb_factory_cfg.json /local/factory/baseband/bb_factory_cfg.json
sync
# then power-cycle (reboot command crashes on this device)
```

If the whole tree is damaged, extract `local_factory.tar.gz` into `/local`.
Restoring `userapp0_mtd16` is a last resort: it needs U-Boot/SD, because it
contains the live rootfs. A bad OTP write cannot be undone in software.

Live JSON baseline: `rf_power_offset = 0`, `rf8003*_init_reg` byte-identical to
stock, so the unit currently uses default RF tables.

## Test hooks (static)

The documented `auxiliary_test`, `sram_dump` and `phy_irq_debug` handlers are
diagnostic toggles/printers:

- `auxiliary_test` reads `0x606804e0` PHY status bits, calls PHY test helpers
  (`0x8a072cfc`, `0x8a05a6d4`, `0x8a05a650`) and prints state.
- `phy_irq_debug` prints IRQ/PHY state through `0x8a018f48` and calls the
  `0x8a05d0xx` / `0x8a055xxx` debug printers.
- `sram_dump` toggles a global flag and prints; no copy loop or file write is
  visible at the handler.
- The documented `rf_cali` table address resolves to a flag toggle that prints
  `DATA LEN` / `close_second_rf8003s` strings, not a capture routine; the CLI
  name-to-handler pairing in `baseband-cli.md` is therefore approximate.

No test hook exposes a sample buffer, DMA route, or ADC window.

## Verdict for path 1

The stock RTOS has no raw-IQ path. A custom image only helps if an undocumented
AR8003/baseband test mux exists; the static map and the test hooks do not show
one. Continuing means blind register experimentation, with `bb_factory_cfg.json`
backed up and OTP off-limits.

## Sample-tap hypothesis (reopens path 1)

Status: **hypothesis, untested on hardware.** The experiment is the `iqprobe`
plugin (`plugin-layer/overlay/plugins/examples/iqprobe/`).

**[C, external] The AR8030 has no sample buffer either, and still gives raw
I/Q.** [AnalogAscention](https://github.com/abdukir/AnalogAscention)
(`docs/HARDWARE.md`) turns the AR8030 into an analog FM receiver. Its authors
found no capture RAM, debug bus or DMA request that carries samples. The only
source is a **sample tap**: a baseband register that always holds each
chain's newest post-filter I/Q sample (chain A `BB+0xe78` low 16 bits, chain B
`BB+0xe74` high 16 bits; 8-bit I low byte, 8-bit Q high byte). The radio CPU
or a memory-to-memory DMA polls it at 8.6–16 M reads/s. Neither the stock
AR8030 firmware nor Open8030 reads `0xe74`/`0xe78`.

**[I] The method above could not have found such a tap on the AR9201:**

- the static MMIO map lists only what the RTOS touches; a tap the RTOS never
  reads is invisible to it;
- the DMA dumps look for a sample *buffer*; a tap is one register;
- `bbdump.sh` and `read_bb_reg` stop at page 5 (`0x606805ff`).
  **`0x60680600`–`0x60680fff` has never been read on hardware.** On the AR8030
  the tap sits in exactly such an unused status bank (`0xe30`–`0xe94`).
- `0x60680528` and `0x60680560`–`0x6068059c` were seen changing on every
  read and filed as energy/AGC; nobody checked whether their values are
  packed 8-bit I/Q.

**[C] The register layouts are not shared.** Open8030's baseband offsets
(frame engine `0x800`–`0xfff`, per-user profiles `0x9a0`+) do not line up with
the AR9201's (`0x01c`, `0x0c0`, `0x308`, `0x340`, `0x4e4`, ...). So the tap
address cannot be assumed to be `0x60680e78`; it has to be found.

**[S] Why it might exist anyway.** The AR8003 hands digital I/Q to the
AR9201 baseband, which needs the same DC-removal, channel-filter and
resampler front end as the AR8030 before the FFT. A debug read-out of that
front end is cheap and was present in the later chip.

### The experiment

1. `iqprobe sweep` over `0x60680600`–`0x60680fff`, read-only, with a
   per-word fsync'd crash journal on the SD card. Once with no VTX, once with
   a VTX linked.
2. `tools/iqprobe_analyze.py sweep` ranks words that change at ≥ 1 MHz and
   toggle many bits in both bytes of a 16-bit half.
3. `iqprobe capture <addr>` on each candidate (pinned CPU, `mlockall`,
   `CLOCK_MONOTONIC` stamps every 256 reads), then
   `tools/iqprobe_analyze.py capture` for I/Q statistics and a spectrum. The
   deciding test is a CW tone at a known offset that shows up, and moves, in
   the spectrum.
4. Repeat step 3 on `0x60680528` and `0x60680560`–`0x6068059c`.

### What a positive result would and would not give

- **Partial I/Q**: bursts while the receiver is on (stock TDD schedule), at
  whatever rate Linux can read the bus (unknown; the sweep TSV measures
  ns/read). `bb_recfg_cmd slot_bw` can narrow the channel to 1.25–5 MHz so
  that a few M reads/s is enough.
- **Continuous capture** would also need the receiver held on with fixed
  tuning and gain, i.e. a patched `a7_rtos` (loadable from a file with
  `boot_assist`, see above) or an RTOS state that keeps the receiver
  listening (sweep/search).
- **Faster reads**: the DesignWare AXI DMA at `0x60620000` sits next to the
  baseband and could copy from a fixed source address, as AnalogAscention's
  DMA path does. That needs a kernel-side owner for the channel; not
  attempted.

### If nothing is found

The fallback is an ADC/readback register inside the AR8003 over SPI
(`read_rf_reg`), which [S] is probably limited to around 100 k single-byte reads per
second: enough to peek at a spectrum, not to receive video.

### First hardware sweep (2026-12-07): `0x800`–`0xfff` is a mirror

`iqprobe sweep --from 0x60680600 --to 0x60681000 --reads 256 --width 32` on
the V1. Raw TSV kept locally as `work/iqprobe/sweep-600-fff-1.tsv`.

- **[C] All 640 words read with no hang.** Median **257 ns per 32-bit read
  from Linux userspace (~3.9 M reads/s)**; a few single reads took 360–780 ns.
- **[C] No word changes at sample rate.** 7 words changed slowly
  (≤ 0.16 M changes/s), all with 1–3 toggled bits in one byte: status/state
  fields, not I/Q. Best I/Q-score 1/8.
- **[C] The block decodes only 2 KiB: address bit 11 is ignored, so
  `0x60680800`–`0x60680fff` mirrors `0x60680000`–`0x606807ff`.** Every page
  starts with `0x77090200` (the `0x000` word), `0x81c` reads `0x82000000`
  (= `0x01c`, TX interleave DMA), `0xb08` reads `0x30170000` (= `0x308`) and
  `0xb40` reads `0x30140000` (= `0x340`). Against the earlier `bbdump.sh`
  capture with no VTX, pages `0xa`/`0xb` match `0x2`/`0x3` in 64/64 words and
  pages `0x8`–`0xd` in 51–62/64; `0xe`/`0xf` match `0x6`/`0x7` in 59/64 and
  53/64. The mismatches are live AGC/status words read at different times.
- **[I] The sweep ran with no VTX linked:** pages `0xc`/`0xd` match the
  no-VTX dump (60/64, 51/64) much better than the linked one (38/64, 32/64).

So the only new territory was `0x600`–`0x7ff` (128 words). Page `0x7`
holds what look like per-chain gain/power statistics (`0x760`–`0x79c`,
`0x720` in the `0x6c1c`/`0x6c3d`/`0x6c7e` family seen cycling at `0x520`),
but nothing there moves at sample rate with the receiver idle.

**Consequence for the hypothesis:** the AR8030's tap sits in a status bank at
`BB+0xe30`–`0xe94` of a 4 KiB block; the AR9201 block has no such upper bank.
If a tap exists it is inside `0x000`–`0x7ff` (only ever read once per word by
`devmem`, never in a tight loop) or in a different MMIO block.

Next run: `--from 0x60680000 --to 0x60680800`, once idle and once with a VTX
linked. Reading `0x000`–`0x5ff` repeatedly can consume read-to-clear status
bits the RTOS ISR expects (`0x000`, `0x344`): at worst a dropped slot or a
link glitch, not a flash change. The four earlier `bbdump.sh` runs read this
range without a hang.

### Second sweep (2026-12-07): the whole 2 KiB block, receiver searching

`iqprobe sweep --from 0x60680000 --to 0x60680800 --reads 4096 --width 32`,
no VTX present (the goggles keep searching for one). Raw TSV kept locally as
`work/iqprobe/sweep-60680000-60680800-idle.tsv`.

- **[C] 512 words, no hang, no visible side effect.** 255 ns per read
  (~3.9 M reads/s). Each word was watched for ~1 ms.
- **[C] No word changes at sample rate.** The fastest change at ~0.12 M
  changes/s (about every 8 µs), and only in 3-bit fields:
  `0x408`/`0x40c`/`0x410` and their twins `0x608`/`0x60c`/`0x610`, values
  of the form `0x0?60` with `?` = 8..e (`0x40c` also `0x29`..`0x2d`).
- **[I] Those 3-bit fields are AGC / gain-state codes**, stepping while the
  receiver hunts. So the receive chain *was* running during the sweep.
- **[C] A second group updates about once per millisecond**: `0x598`,
  `0x650`, `0x658`, `0x71c`, `0x728`, `0x73c`, `0x764`, `0x794`, `0x7d0`.
  `0x760`–`0x79c` hold pairs of 16-bit values (e.g. `0x04a4`/`0x069d`);
  **[I]** per-chain power/energy measurements per slot or search step.
- **[C] The earlier "changes on every read" note for `0x528` and
  `0x560`–`0x59c` does not hold while searching:** only `0x598` changed (twice
  in 1 ms).
- **[I] `0x400`–`0x4ff` partly aliases `0x600`–`0x6ff` with no VTX**
  (`0x408`–`0x410` behave exactly like `0x608`–`0x610`).

**Verdict for the baseband block [I, strong]:** with the receiver running and
the AGC visibly active, an AR8030-style tap would have shown thousands of
changes per word. None did. The AR9201 baseband register block
(`0x60680000`–`0x606807ff`) has no sample-tap register. A linked VTX is not
expected to change this: the receiver is already on while searching.
Residual gaps: 8/16-bit reads were not swept (the AR8030 returned different
data for a 16-bit read at one address), and words were watched for only
~1 ms each.

Remaining places a tap could live, in order of cost:

1. **Another MMIO block** between the AR8003's digital I/Q interface and the
   baseband (an RF-interface / front-end block). Find it statically: list every
   peripheral base the `a7_rtos` image touches and subtract the ones the DTB
   names.
2. **The AR8003/AR8003S over SPI** (`read_rf_reg`): single-byte readbacks only,
   [S] about 100 k/s at best. Enough for a coarse spectrum, not for video.

### Static scan: every MMIO block the RTOS touches (2026-12-07)

`tools/rtos_mmio_map.py work/a7_rtos.bin work/dtb0.dtb` lists every
`movw`/`movt` constant, every lone `movt` base and the register offsets
reached through it (following `ldr`/`str`/`ldrh`/`add` on the same base
register), groups them per page, and marks pages the DTB does not name.
`--block <addr>` lists each register with the (approximate) function names
from `a7_rtos-idents.tsv`. Inputs are from the official 39.44.18 OTA
(`cf503213…`); the RTOS payload MD5 matches the one above
(`92dfa07d…`).

- **[C] The baseband block: 438 code sites, 147 distinct registers**, all in
  `0x60680000`–`0x606807ff` plus the SPI controller at `0x60681000`
  (`0x008`/`0x010`/`0x014`–`0x01c`/`0x028`/`0x060`). Nothing above
  `0x7ff`, consistent with the mirror found on hardware. The linear scan
  in `receive-path.md` missed most of these because it only saw direct
  constants.
- **[C] One undocumented radio-side block: `0x60640000`, packet buffers.**
  Byte-copy helpers at `0x8a078160`–`0x8a078214` write to `0x60644001+`
  and read from `0x60648001+`; `0x8a0781d0` returns `0x60648000`. Callers:
  `slave_fill_br_pkt`, `mlme_ap_dispose_br_data_pkt`,
  `mlme_ap_proc_br_pre_tx`, `mlme_sta_proc_set_mac_add_temp` (TX side,
  `0x60644000`) and `freq_sweep_isr`, which copies an up-to-2047-byte
  received packet out of `0x60648000` while searching. **[I]** TX/RX
  broadcast-packet SRAM: decoded bytes, not samples.
- **[C] `0x60684c2c` is a false positive**: `0x4c2c` (19500) is a divisor
  in `phy_power_update_pwr_ctl` (`0x8a07d4b4`); the code writes BB
  `0x0f8`/`0x0d4`.
- **[C] "Golden mode" (`ar_bb_goden_mode_open`, `0x8a08db58`) is not a
  capture mode.** Enable writes BB `0x040 = 0x35767976`,
  `0x060 = 0x66006644`, `0x0b8 = 0x3001023b`, `0x0bc = 0x786f`, RF register
  `0x66 = 0x15` on SPI device 5, and pulses bit 0 of BB `0x000` with the top
  byte `0x7f` (disable: `0xff`). **[I]** A fixed factory link-test setup.
- **[C] `capture` / `slave_capture` / `capture_ok`** are the slave's
  acquisition of the master's frame timing, not a sample capture.
- **[C] Every other undocumented page in `0x40000000`–`0x6fffffff` with
  real register traffic belongs to camera/display/video code**: ISP
  (`0x64800000`, `0x64a00000`), MIPI RX (`0x645d0000`), HDMI RX
  (`0x645e0000`), Wave5 VPU (`0x62400000`), VIF/DVP (`0x42f00000`), CEVA
  image pipeline (`0x42700000`), GPIO glue (`0x40080000`).

**Verdict [I, strong]:** the AR9201 has no CPU-visible place where the
AR8003's I/Q samples land. The radio-side MMIO is the 2 KiB baseband
register block, the SPI controller to the AR8003s, and TX/RX packet SRAM
for decoded broadcast data. The baseband block was swept on hardware
with the receiver running and holds no sample tap. Raw I/Q on the V1
would need vendor documentation of a test mux, or a hardware tap on the
AR8003-to-AR9201 I/Q interface.

What the radio *does* expose to software: per-chain power/energy words
(`0x598`, `0x650`/`0x658`, `0x760`–`0x79c`), AGC state (`0x408`–`0x410`),
SNR/LDPC statistics, and the frequency-sweep machinery (`bb_fs_restart`,
`freq_sweep_isr`, `BB_SweepSkyEnergy`). That is enough for a coarse
per-channel energy scanner, not for I/Q.

### `sram_dump` has no consumer (2026-12-07)

**[C]** The `sram_dump` handler (`0x8a04ed7c`) XORs byte `0x8a4ac2e6`
(debug struct `0x8a4ac258` + `0x8e`) and prints enabled/disabled. Of the 41
functions that build `0x8a4ac258` with `movw`/`movt` and load or store
through it, the only ones that touch `+0x8e` are the CLI handlers in the
`0x8a04e9xx`–`0x8a04eaxx` region (toggle and print). No literal-pool copy of
the base and no getter returning it exist. **[I]** The flag is a dead debug
switch: no SRAM or sample dump is behind it.

### Write experiment: `iqflip` (2026-12-07, host-tested only)

With every read-only and static avenue exhausted, the only remaining way to
test for a hidden sample path is to set undocumented baseband bits and watch
for a buffer that starts filling at sample rate. `iqflip`
(`plugin-layer/overlay/plugins/examples/iqprobe/src/iqflip.c`) does this under
fences:

- **Allowlist.** `tools/iqprobe_allowlist.py` classifies every 32-bit word of
  the block from the RTOS image: `deny` (touched by any TX/power/FEM/LNA/RF/
  reset/DMA-base function, or on a fixed denylist: `0x000`, `0x01c`, `0x0c0`,
  `0x308`, `0x340`, `0x344`, `0x4e4`), `rx`, `other`, `unref`. On 39.44.18:
  rx=9, other=18, unref=377, **deny=108**. `iqflip` never writes a `deny`
  word, and only writes tiers named in `--tiers`.
- **Scope.** Writable mapping is `0x60680000`–`0x606807ff` only.
- **Reversibility.** Each write is journalled to the SD card (orig value,
  fsync) before the write and restored right after a short dwell; `iqflip
  restore` replays the journal after a hang. OTP is never touched (the RTOS
  has no OTP write path; `rf-reassessment`/`rtos-iq-hunt` calibration notes).
- **RF containment.** Refuses to write without `--i-have-rf-containment`,
  because an unknown bit could change what the radio emits. Intended use is a
  dummy load or shielded setup.
- **Observation.** After each flip it watches the three DDR buffers
  (`0x30140000`/`0x30170000`/`0x301b0000`), the RX SRAM (`0x60648000`) and
  every BB register, and flags any that change far above the ~1 kHz status
  cadence. A hit is characterised with `iqprobe capture`.

Host test `tools/iqflip-test.sh` verifies the refusal without the flag, the
deny-tier refusal, detection of a synthetic mux bit, full restore (block hash
unchanged, journal cleared) and journal replay.

**Not yet run on hardware.** Prior probability of a hidden mux is low
(~16 k candidate single bits; combination-gated muxes would be missed; no
evidence one exists on the AR8003/AR9201). The payoff if a hit lands: samples
in a DDR buffer, which the A7 cores plus the imaging DSP could demodulate with
a port of the AnalogAscention pipeline.
