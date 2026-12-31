# RTOS raw-IQ hunt (path 1)

> **Working log (7–15 December 2026), kept for the evidence.** Entries are in the order they
> happened, so "not yet run" and "untested" were true when written. The outcome is in
> [`analog-iq-research.md`](analog-iq-research.md): no software route to raw samples was found.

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

**[C] The overall register layouts are not shared** (but see `ar8030-kinship.md`: one sub-block, 9201 `0x240`–`0x2ff` = AR8030 `0xc10`–`0xccf`, is identical, and the 1 ms-per-word sweeps below have a step-gating gap closed by `iqprobe watch`). Open8030's baseband offsets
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

## Hardware run of the write experiment (negative) + SRAM characterization

Ran `iqflip run --tiers unref` live on the goggles over SSH (RNDIS
192.168.3.100, dropbear; `KexAlgorithms=diffie-hellman-group14-sha256`, the
curve25519 path drops at the ECDH reply), RF ports contained, every write
journalled and restored.

- **2031 flips across the first 71 registers (0x60680030..0x6068025c),
  all restored cleanly.** The pass was stopped at ~16% once the control
  below settled the question.
- **"RX-SRAM hits" are not causal.** 71 registers showed bits that appeared
  to make the RX packet SRAM (0x60648000) churn at ~920 words/window. A
  baseline capture with **no write** (`iqgrab --set R:0x0`) shows the *same*
  churn: 913.9 changed words/frame and I/Q-lane variance 4357/4275, versus
  911.4 and 4352/4263 with the candidate bits latched. The SRAM is churning on
  its own; the flip "hits" were measuring the stock receiver's normal
  packet-SRAM activity, not a tap the write enabled. The suspiciously-constant
  ~920 rate across every hit was the tell.
- **No DDR buffer ever churned** under any of the 2031 writes.

**What the live SRAM actually holds (tool: `iqgrab`, 256 frames x 16 KiB).**
The changing bytes are *not* raw I/Q:
- Structured as **8 ring slots of 2 KiB**; within each slot only the last 512
  bytes (0x600..0x7ff) change, the first 1536 are static.
- The changing data has a **fixed 8-byte record period** (per-lane entropy
  minimises at stride 8 and is flat at 16/32), **per-lane entropy ~0.4-1.6**
  (raw I/Q would be ~8.0), 4-7 distinct values per lane, and byte 6 is the
  constant marker **0x38 (94%)**. This is decoded-domain packet/symbol data
  with a fixed framing template, not ADC samples.

**Conclusion.** Together with the two earlier register sweeps (no sample-rate
register) and the static MMIO scan (the only radio-side MMIO is the baseband
block, the SPI controller and the packet SRAM), this closes the register-
reconfiguration avenue: **the AR8003/AR9201 receive chain in these goggles
exposes no CPU-visible raw-I/Q tap, and no baseband register bit routes samples
to CPU-readable memory.** The only live RX data the CPU can read is already
past demodulation/FEC. The AnalogAscention AR8030 sample-tap register has no
exposed equivalent here. The one remaining route to raw I/Q would be custom
baseband/CEVA-DSP firmware that adds a tap inside the baseband block — a
firmware-reflash project, not a plugin register write.

Tool added: `plugin-layer/overlay/plugins/examples/iqprobe/src/iqgrab.c` —
latches allowlisted, non-deny baseband bits (same fence/journal as iqflip,
`--i-have-rf-containment` required) and dumps a sink window with per-frame
change and I/Q-variance stats. Used here for the baseline control and the
SRAM characterization.

## Static RE finding: a reachable RF energy-sweep (power spectrum), not I/Q

Decompiler providers were unavailable (REA: no Ghidra/Hopper/IDA/Kuna), so this
is from the RTOS string/symbol tables and ARM objdump of `work/a7_rtos.bin`
(load base 0x8a000000).

**What the stock firmware exposes.** The baseband has a frequency-sweep /
"sky energy" scanner, separate from (and not to be confused with) the camera
autofocus `AF_FULLSWEEP`/`af_*` code:

- `BB_SweepSkyEnergy` @ 0x8a083794 and `freq_sweep_isr` @ 0x8a057764 sweep the
  two 5.8 GHz sub-bands (`u16_band0SweepFrq`, `u8_band0SweepChannelCnt`,
  `u16_band1SweepFrq`, `u8_band1SweepChannelCnt`) and record **one RF energy
  value per channel**.
- The raw energy is converted to a calibrated figure (dBm) by a table
  interpolation routine (the vcvt/vcmpe float code at ~0x8a0838b0), then stored
  in an `fs_result` structure (`cmd_fs_result`, `phy_fs_result_debug`,
  `phy_fs_result_plug on|off`, `fs_result NULL`).
- Trigger/readout paths that already exist:
  - Console: `bb_fs_start`/`bb_fs_restart chn_num chn_table` (channels are
    5000 + 10*N MHz), and `cmd_fs_result` to print the spectrum.
  - RPC from Linux: `bb_cmd_bb_special_ctl` carries the `SP_CTL_SET_CMD_SLAVE_
    SCAN_START | SCAN_STOP | SCAN_DUMP | SLAVE_CAPTURE | SLAVE_CAPTURE_END`
    subcommands, plus `SP_CTL_MA_*` pairing/RSSI commands.

**The energy source is CPU-readable.** `freq_sweep_isr` reads the sweep state
and energy from the baseband block at base **0x60680000**, offsets **0x440,
0x444, 0x528 (byte-swapped), 0x5d0, 0x5dc, 0x37c, 0x17c** - all inside the
2 KiB window iqprobe already maps read-only via /dev/mem. So a plugin can read
the energy/sweep words directly, and/or trigger a sweep and read `fs_result`.

**Reframing the goal.** Raw complex I/Q remains unreachable (it never leaves the
baseband HW/CEVA DSP - confirmed by the MMIO scan, two register sweeps, the
debunked write experiment, and the decoded-packet SRAM characterization). But
the firmware does expose a **per-channel RF energy spectrum** over the goggles'
own radio - a coarse spectrum-analyzer capability. That is the realistic
"at least partial" signal-sampling result: power vs frequency, not I/Q.

**Open items to validate on hardware (read-only, safe):**
1. Identify which of {0x440,0x528,0x5d0,0x5dc,0x37c} is the per-channel energy
   word vs sweep counters/state, by reading them while the goggles acquire a
   known transmitter on a known channel.
2. Confirm `fs_result`'s memory location/format (count, units) for a clean
   readout, vs polling the raw energy word per channel.
3. Decide trigger path: passively read during stock sweeps, or actively drive
   `bb_fs_start` / `SP_CTL_SET_CMD_SLAVE_SCAN_*` via the baseband RPC.
Proposed tool: a read-only `iqprobe spectrum` mode that samples the energy
words with timestamps while the user tunes across channels with/without a
transmitter present.

### Hardware confirmation of the energy register (read-only)

Sampled the candidate sweep/energy words via `busybox devmem` and a tight-loop
`iqprobe capture` (read-only, safe in any RF state):

- **0x60680528 is the live energy word.** Byte-swapped (the ISR reads it with
  `rev`) it is a ~24-bit value that updates at ~15-29 kHz and fluctuates
  non-monotonically: among changes, **50% up / 50% down** (a counter would be
  ~100% up). Captured 200000 reads at 3.7 M reads/s; ~1.5 k distinct updates.
- **Dynamic range ~48 dB** (min..max ~65000x) with a periodic envelope
  (a low-Hz fundamental plus harmonics) - i.e. real RF energy with temporal
  structure, not a static noise floor.
- The other sweep words are config/state: 0x606805d0 = 0x0021001f (channel
  counts), 0x6068037c / 0x6068017c static; 0x60680340 = 0x30140000 confirms it
  is a DMA-base register (correctly in the write DENY list), 0x60680344 pairs
  with it. 0x60680440/444/5dc read 0 while idle.

**Caveat:** RF containment state after the reboot is unknown, so the periodic
envelope could be an external transmitter's burst/frame structure *or* the
firmware's own sweep/AGC retune cadence. Disambiguating needs a known
transmitter on a known channel.

**Net:** reading 0x60680528 (optionally while stepping channels through the
stock sweep) yields a received-power time series / per-channel spectrum from the
goggles' own radio - the realistic "at least partial" signal sampling. It is
already capturable today with `iqprobe capture 0x60680528` (read-only, fenced).
Raw complex I/Q is still not exposed anywhere CPU-visible.

## Does a RAM-patched RTOS reopen raw I/Q? (2026-12-09)

A one-boot patched RTOS now runs on hardware (goggles-session-runbook.md §F).
What that adds over Linux `/dev/mem`, which already read and wrote the whole
baseband block:

- **Same bus, same registers.** CPU3 sees the same `0x60680000` block, packet
  SRAM and DDR buffers that Linux already swept (no tap, no sample buffer).
  Running the probe from the RTOS changes nothing for those.
- **[C] The RTOS runs in the ARM secure world.** Its exception entry at
  `0x8a000ae8` reads, modifies and writes SCR (`mcr p15,0,rX,c1,c1,0`), and the
  start-up code at `0x8a0009a8` conditionally writes NSACR. Both are secure-only.
  Linux is non-secure. This is the only new access class. It matters only if a
  radio memory is TrustZone-hidden; nothing points to one (the RTOS itself never
  touches any radio address outside BB/SPI/SRAM).
- **Safe AR8003 SPI access.** The RTOS owns the SPI controller (`0x60681000`).
  A patch could dump all RF8003 registers without racing it. Test modes there
  would still deliver samples into the baseband, not to memory.
- **Init-time control and tight loops** on CPU3 (faster than Linux's ~2 M reads/s),
  which is useful only once a tap exists.
- `bb_dump`: decoded stream only (baseband-cli.md). There is no I/Q-calibration
  code reading samples: RF8003 calibration is factory register tables
  (`u8_rf0*RegsCntAfterCali`), and the AR8020 SDK has no capture API.

Remaining untested cracks, all low prior (the fpvOS AR9201/AR8030 study also
found no on-chip I/Q): the 84% of unreferenced BB bits `iqflip` never flipped;
unmapped gaps `0x60650000–0x6067ffff` and `0x60682000+` (never read, could
fault); a full RF8003 register dump/test-mode search.

## Patched-RTOS probes on hardware (2026-12-09)

Address note: the RTOS payload maps at **`0x8a000000 + payload offset`** (code
starts at `0x8a000800`). Addresses in this section use that base; earlier
sections that used a `+0x800` base were corrected.

Method: a one-shot SD hook in `/local/shell/run.sh` boots `SD:/rtos-test/once.img`
once (goggles-session-runbook.md §F). Probe code lives in a zero cave at
`0x8a3f0000` (unreferenced, read-only text). Results go to DDR `0x8e800000`
(unused RTOS-reserved RAM), which Linux reads with
`work/rtos-exp/memtool/memtool`. The RTOS L1 table (`0x8a4f0000`, read live)
identity-maps `0x60000000–0x7fffffff` as secure device memory, and RTOS data at
`0x8a400000–0x8fdfffff` as RW normal. Sources: `work/rtos-exp/probe/*.S`;
results: `work/rtos-exp/*-result.bin`.

**Gap probe** (`gapprobe.img`: reset-path hook `0x8a000968`, MMU off, secure):
first 256 B of every 4 KiB page.
- `0x60640000–0x6067ffff`: the packet-buffer block repeated with a 64 KiB alias.
  It holds only power-up SRAM content, nothing new.
- `0x60682000–0x6069ffff`: the SPI controller (DesignWare SSI, `COMP_VERSION`
  `0x3332322a` = 3.22a) mirrored every 8 KiB, alternating with zero pages.
- **`0x606a0000`: no slave responds; the read stalls the core** (stopped there,
  94 pages done).
- The secure reads of `0x60648000–0x6064bfff` are byte-identical to Linux
  non-secure reads, so there is no TrustZone filtering on the radio side.

**RF8003S register dump** (`rfdump2.img`: hook at the success return of
`rf8003s_init`, `0x8a096544`). The goggles use RF8003**S**; the init dispatcher
at `0x8a07e35c` picks it, and the RF ops live at `*(0x8a4b2ce4+0x88)`. The hook
starts a CMSIS timer (`osTimerNew 0x8a005f8c`, `osTimerStart 0x8a0060b0`); its
callback calls `rf_read(sel, reg, &b)` (`0x8a07e790` → `0x8a095f80`;
chip-select = BB `0x60680000[10:8]`, idle value 2) with IRQs masked. It reads
128 registers for each select 0–7, four passes 10 s apart, with 0 errors.
- Only **selects 5 and 7** answer (the two RF8003S); the others read 0.
- Each chip has about 36 static config registers and 19 that changed with radio
  state (searching, no VTX): `00, 1a, 36–48, 3e/3f, 66, 6a–6f, 7c–7e`. All are
  8-bit configuration or status values. None behaves like a sample port.
- At SPI speed (8-bit reads, well under 1 M reads/s) an RF-chip register could
  at best give slow level/status values, never 20 MHz I/Q.

**Verdict:** RAM-patching the RTOS does not open a raw-I/Q path. Secure access
sees the same radio memory, the unexplored gaps are mirrors, and the RF8003S
register file is configuration and status. The only untested item left is the
84% of unreferenced BB bits that `iqflip` never flipped (from Linux; low prior).

### Checking for the AR8030 sample tap on AR9201 (2026-12-09)

The fpvOS devs expect an analog tap like the AR8030's. On AR8030 it is
`BB+0xe78` (chain A) / `BB+0xe74` high half (chain B), in a status bank at
`0xe30–0xe94` (AnalogAscention `docs/HARDWARE.md` §3).
- On AR9201, `0x60680800–0x60680fff` mirrors `0x000–0x7ff` (above), so the
  baseband register file is 2 KiB. Raw offset `0xe74` is a mirror of `0x674`,
  which is static.
- With the +0x9d0 shift measured on the shared `0x240`↔`0xc10` block, the tap
  would be at `0x4a4`/`0x4a8`. During search both read 0 in every pass at 8-, 16-
  and 32-bit width (`watch-w*-search.tsv`). The mapped bank `0x460–0x4c4` is 0,
  except `0x468`/`0x46c` = `0x00ffffff`.
- No word in `0x000–0x7ff` changes at sample rate. The fastest ones
  (`0x408–0x410`, mirrored at `0x608–0x610`) take a small set of AGC-like values.
- `0x528`, `0x52c` and `0x560–0x59c` hold random-looking bytes. A 3.87 M reads/s
  capture shows they change once every ~27,800 reads, about every 7.2 ms
  (~139 Hz, once per search attempt). These are latched per-attempt
  measurements, not a running sample.

Not excluded: a tap that the hardware feeds only while a receive step is held or
running endlessly (the AR8030 analog mode holds the search: `ar_aa_analog_mode`
in `open8030-analog.patch`), or one gated by a control bit we have not flipped.

### Held-receive probe (bbhold.img, 2026-12-09)

`work/rtos-exp/probe/bbhold.S`, hooked like rfdump2 at `0x8a096544`. A 2.5 s
periodic RTOS timer ran 6 passes. Each pass masked IRQ+FIQ on the RTOS core, so
the search could not step while the radio hardware kept its last LO and receive
setup. Passes 3–5 first spun 49 ms inside the hold. Each pass then read every
word of `0x000–0x7fc` 128× back to back (16.5 ms), followed by 2048
back-to-back reads of `0x4a4`, `0x4a8`, `0x528`, `0x408` and the most-changing
word. Result: `work/rtos-exp/bbhold-result.bin`.
- CNTVCT runs at ~252 MHz (630 M ticks per 2.5 s period). A BB read from the
  RTOS core takes 62 ticks ≈ **246 ns (~4 M reads/s)**, the same as from Linux,
  so the bus bridge sets the limit, not the CPU.
- In every pass, only `0x408–0x410` and their `0x608–0x610` mirror changed.
  They took 2–6 changes per 127 reads and 2–14 distinct values per 2048 reads,
  with 1–3 toggled bits in byte 1/3 (the `0x?60` pattern). This is the
  hardware AGC/level loop still running during the hold, which shows the
  receive chain stayed live.
- `0x4a4`/`0x4a8` (AR8030 tap mapped by +0x9d0) stayed 0 in all 6×2048 reads.
  `0x528` was frozen within each hold (it changes once per search attempt).
- Verdict: with the receiver held live on one LO, no baseband word behaves like
  a sample tap. A tap that is enabled by configuration (the AR8030 analog step's
  receive word / bandwidth code) remains untested.

### Answering "is there an AR803x-style tap?" from the code (2026-12-09)

**How the AR8030 tap behaves** (AnalogAscention `engine/aa_engine.c` near the
sweep-mode and analog-mode setup, `engine/ardsp.c` vertical-interval note):
- The tap is fed by the receive chain, but it **freezes whenever the receiver
  re-arms**: during search/recovery restarts and frame detection, and around
  vertical sync. It then holds its last sample.
- AnalogAscention stops those restarts (firmware request `0x0c5a0047`). It then
  rewrites the radio's **frame program** into one long measurement step:
  `0x810 = 0x0080183a` (slot bytes `3a 18 80`), `0x814 = 0`,
  `0x870 = 0xfdd` (users 13, 13, end), `0x980` = step length. Filter code goes
  in `0x9f8[10:8]` (user 11's receive word). The fallback, the plain broadcast
  receive, also gives samples, with freezes.
- Frame-program format (Open8030 `src/command.c`): one byte per slot at
  `0x810+` (bit 7 = end, bits 5:4 = mode, bits 3:0 = opcode), user nibbles at
  `0x870+`. Stock AR8030 has `0x810 = 0x2309113a` and `0x814 = 0x0080183a`.

**What the AR9201 has:**
- The same kind of measurement step. `0x528` is the sweep-energy result:
  `freq_sweep_isr` (`0x8a05775c`) and `BB_SweepSkyEnergy` (`0x8a08378c`) read
  it. In the bbhold run `0x528` changed **during** IRQ-masked holds (it differs
  from its `0x728` mirror read ~8 ms later), so the hardware runs the step by
  itself.
- Candidate frame program: live `0x118 = 0x3e313e3e`, `0x11c = 0x0b80183e`.
  Slot bytes `3e 3e 31 3e 3e 18 80` would end with the AR8030's
  measurement-step byte `0x18` and the end marker `0x80`. Only the init tables
  (`0x8a0915ec`, `0x8a0927d4`) write `0x100–0x1ff`; the runtime does not
  (static scan, `bbmap.py`). Unconfirmed.
- No firmware code touches `0x460–0x4ac`, where the +0x9d0 map would put the
  AR8030 status bank and taps. The AR8030 tap is not used by its stock firmware
  either, so this alone proves nothing.
- A frozen tap would still hold a nonzero, I/Q-looking value that differs
  between holds. Across the 6 holds, the words that were static within a hold
  but differed between holds are: AGC/level `0x450–0x45c`, `0x4dc`, `0x508`,
  `0x520`, sweep energy `0x528/0x52c`, the bin-like counters `0x560–0x59c`, and
  `0x70c`/`0x71c`. All are firmware-read status or counters. `0x4a4`/`0x4a8`
  were exactly 0 every time.

**Conclusion:** the AR9201 really is AR803x-like: same frame-program byte
format, same kind of measurement step, overlapping register blocks. But during
search the hardware runs the very step that keeps the AR8030 tap live, and no
word in the 2 KiB block (the upper 2 KiB is a mirror, unlike AR8030's 4 KiB)
carries or freezes a sample. The one untested variant is a single long
measurement step replacing the program (AnalogAscention's sweep mode). That
needs the AR9201 step-length register and confirmation of `0x118/0x11c`.

### RTOS reverse engineering for the tap question (2026-12-09, continued)

- **BB init tables.** `0x8a0915ec` and `0x8a0927d4` (two configurations) were
  run in unicorn (`initemu.py`). They write 253/256 words in `0x000–0x3ff`.
  Aligned against Open8030's AR8030 board profile, the **only** shared block is
  `0x240–0x2e4` ↔ `0xc10–0xcb4` (24 identical words at +0x9d0). Every other
  shift matches at most 1 word. The rest of the AR9201 layout is its own, so
  AR8030 addresses outside that block cannot be carried over by an offset.
- **Scan engine control.** `BB+0x000` is the master control word. Bits 0, 1
  and 22 are resets (`phy_system_reset_slave` `0x8a0778e4`). The
  search-step helper `0x8a06a424` (called from `slave_scan_start`/
  `slave_capture`) stops a step by clearing `0x000` bits 2/23/27/31,
  `0x070[31:24]`, `0x210` bit 6 and `0x150` bit 31, setting `0x074[15:8]=0x87`
  and `0x224` bit 7. It starts one by clearing `0x224` bit 7 and setting
  `0x000` bits 2 and 23. `slave_capture` reads frame timing from
  `0xa4[31:16] − 0xa0`, so these are timing captures, not step lengths.
- **Measurement step.** `0x528` (sweep energy) updated by itself during
  IRQ-masked holds: in passes 0–3 it differs from its `0x728` mirror read
  ~4 ms later. The hardware ran the measurement step on its own, which is the
  state that keeps the AR8030 tap live.
- **No observation bank.** The AR8030 bank that holds the taps
  (`0xe74`/`0xe78`) also has the trigger/status word `0xe6c` and the
  free-running counter `0xe90` (AnalogAscention DMA stamps). The AR9201 has the
  per-chain gain status (`0x450`/`0x454`, like AR8030 `0xe30`/`0xe34`). But no
  word in its 2 KiB block runs continuously: the most active word, `0x40c`,
  changed on 59 % of Linux reads and on ≤ 6/127 reads in the holds, with AGC
  values. Anchored on the gain status (+0x9e0), the taps would map to
  `0x494`/`0x498` and `0xe6c` to `0x48c`. All three are 0.
- **Frozen-tap case.** On AR8030 the tap holds its last sample while frozen,
  not 0. Across 6 holds, every word that was constant inside a hold but changed
  between holds is a firmware-read status word (list above). None is unexplained.

**Verdict, stronger:** the AR9201 shares the AR8030's chain and front-end
lineage (one identical register block, the same per-chain gain status, the
same kind of measurement step). It does not expose the AR8030's
observation/debug bank (taps, `0xe6c`, the `0xe90` counter) in any receive
state we can reach: search, autonomous measurement step, or held. The only way
left would be an undocumented enable bit for a hidden bank (bit-flip search),
or a hardware tap on the RF8003S↔AR9201 I/Q lines.

### Live access to the RTOS from Linux (2026-12-09, software only)

The RTOS's FreeRTOS+CLI shell is reachable from Linux without a reboot; this
replaces the one-shot SD boot for most experiments.
- **Path.** `remote_cmd_register` (`0x8a0183dc`) registers an `rpc_fs` device
  `remote_cmd` (`rpc_fs_register_dev_with_mask` `0x8a099424`). Its write op
  `cmd_write` (`0x8a018294`) runs one command line through
  `FreeRTOS_CLIProcessCommand` (`0x8a00bdd8`). Linux `rpc_fs.ko` turns each
  RTOS device into a misc device, so `/dev/remote_cmd` exists. Stock
  `/usr/bin/rtcmd` writes its arguments there (it was already noted in
  `userspace-inventory.md`, but not what it reaches).
- **Output.** Handlers print with `log_printf`; `cmd_write` drops the reply
  buffer. The log is a ring `log_output` (`loggers_init` `0x8a0134c8`: 4096
  slots × 256 B, byte 0 = level). The device's ioctl `0xf`
  (`remote_cmd_ioctl` `0x8a0181e8`) returns its address, and stock
  `ar_logcat` streams it.
- **Commands.** 84 registered (`work/rtos-re/cli_commands.json`, extracted from
  the definition structs). Useful ones without any patch: `read_reg ADDR`,
  `wr_reg ADDR VAL` (any 32-bit address, `strtoul`), `read_bb_reg`/
  `write_bb_reg PAGE REG`, `read_rf_reg`/`write_rf_reg`, `hwbp set ADDR TYPE
  LEN` (hardware break/watchpoints), `slave scan|capture ...`, `bb_hold`,
  `candidate_dump`, `super_frame_dump`, `top`, `mem`, `int`.
- **Memory map (L1 table `0x8a4f0000`, read live; `mmu_build_tables`
  `0x8a00d13c`).** Text `0x8a000000–0x8a3fffff` is **read-only**, executable
  (`0x19c0e`: AP2 set); data `0x8a400000–0x8fdfffff` read-write,
  execute-never (`0x11c1e`); MMIO `0x2c000000–0x4fffffff`,
  `0x60000000–0x7fffffff`, `0x83800000–0x838fffff` and
  `0x90000000–0x9fffffff` strongly ordered (`0x10c12`). Everything else is a
  fault entry. DACR = client for all domains. (A first live load assumed the
  text was writable; its first `wr_reg` took a permission fault at
  `0x8a380000` and killed the RTOS.)
- **Live code (works on hardware, 2026-12-09).** The L1 table is in writable
  RAM, so one `wr_reg` maps the unused VA `0x88700000` to the reserved,
  unused PA `0x8e700000` as a read-write-executable section (`0x8e711c0e`).
  The patch is written through the identity data mapping of that PA. The
  firmware's whole-cache routines (`dcache_clean_all` `0x8a1ba17c`,
  `icache_bp_inv_all_is` `0x8a1ba310`) and then the patch's init run through
  the `phy_irq_debug` handler slot (`0x8a465748+8`). `rtos-sdk`'s
  `make EX=<ex> live` builds that script; a 1 KiB patch loads in ~3.5 s.
- **Name fixes.** `0x8a00467c` is `vPortEnterCritical` (it increments the
  nesting count; `xQueueGenericReset` calls it first) and `0x8a004720` is
  `vPortExitCritical`; the assert-based pass had them swapped. `0x8a004638` is
  `vPortEndScheduler`.

**Experiments this enables** (`rtos-sdk/examples/stepobs.c`, live command
`sdk_obs MS [restart] [OFF=VAL[/MASK] ...]`): with IRQ+FIQ masked on the RTOS
core, apply up to 4 masked baseband writes (reset bits of `0x000` refused),
optionally rerun the scan-step stop/start sequence at register level, watch
all 512 words for MS ms, capture the most active non-AGC word 4096× back to
back, then restore everything and unmask. Candidates:
1. Single measurement step (AnalogAscention's sweep mode, by analogy):
   `sdk_obs 50 restart 0x118=0x0080183e 0x11c=0`, plus the stock program as
   control (`sdk_obs 50 restart`). The AR9201 step-length register is still
   unknown, so this tests whether the program word is taken at all.
2. Bit-flip search for a hidden enable: one bit per run over words the
   firmware never writes (`tools/iqprobe_allowlist.py` "unref" class).

### Live held experiments on hardware (2026-12-09, goggles only)

`sdk_obs` (`rtos-sdk/examples/stepobs.c`) loaded live; records in
`work/rtos-exp/live/obs*.bin` (`rtos-sdk/tools/obs_report.py`). Each run
masks IRQ+FIQ on the RTOS core, reads all 512 words ~7× per ms (68 CNTVCT
ticks per read), then reads the most active non-AGC word 4096× back to back.
- **#1 `sdk_obs 20` (baseline).** Only AGC (`0x408–0x410`: ~50 % of rounds),
  gain status (`0x450–0x45c`) and the measurement results changed. Sweep
  energy `0x528/0x52c`, `0x520` and the bins `0x560–0x59c` updated 3× in
  20 ms: the receiver keeps measuring about once per 7.1 ms frame with the
  firmware frozen. Capture of `0x51c`: 0/4095 changes.
- **#2 `sdk_obs 50 restart` (control).** The register-level step stop/start
  takes effect: gain words restart from `0x00600000`-type values, the bins
  clear to 0, `0x510–0x518` change state. Same activity classes otherwise.
- **#3 `sdk_obs 50 restart 0x118=0x0080183e 0x11c=0`.** The program words
  read back as written (they are plain RW), and were restored to
  `3e313e3e`/`0b80183e`. No word changed faster than the frame-rate results;
  capture 0/4095.
- **Verdict for this variant:** replacing the frame program with a single
  `3e 18 80` measurement step does not expose a sample-rate word in the
  2 KiB block. (Unknown: whether the hardware ran that program at all, since
  the measurement results look the same with the stock program.)

### Bit-flip search under hold (2026-12-09)

Every baseband word in `0x030–0x5fc` that the RTOS never references
(`flip-allow.tsv` tier `unref`, 249 words, minus `0x000`) was set to all-ones
and then all-zeros for one 5 ms `sdk_obs` hold each (restored before release),
with a no-write baseline every 40 words: 505 runs in two batches
(`work/rtos-exp/live/flip{1,2}.*`, analysis `flipan.py`).
- **`0x1f8 = 0xffffffff` crashes the RTOS** after release: "invalid rx_slot_rdout
  harq_rdout_start_addr=0", then a null read in a MAC-task helper
  (`0x8a06dc48`, called from `mac_data_ap_init`). Excluded; power-cycle needed.
- **No word ever changed faster than once per frame** outside AGC
  (`0x408–0x410`). The most active non-AGC word in any run was `0x53c`/`0x73c`
  at 6/36 rounds, a baseline result word. Writes only shifted which
  frame-rate result words updated (`0x520`, `0x570–0x58c`, `0x404`, `0x448`,
  `0x534/0x538`), one change per run.
- **Verdict:** no hidden sample-rate readout in the 2 KiB block via single
  never-referenced words, with no VTX transmitting. Not covered: words the
  firmware does reference (`rx`/`other` tiers), multi-word combinations, and
  other register blocks.

### Coverage batch (2026-12-09): other windows, then a DMA-block crash

`sdk_obs` gained `@BASE` (watch another 2 KiB window) and up to 8 writes.
Batch `work/rtos-exp/live/cov.*`: BB plus the packet windows `0x60640000`,
`0x60644000`, `0x60648000`, `0x6064c000`, each plain / restart /
restart + single-measurement program.
- **`@0x60620000` (DW AXI DMA) killed the RTOS**: the read of `0x60620038` took a
  synchronous external abort. Unprobed peripheral; removed from the allowed
  windows. The 8-word group flips and the 27 `rx`/`other` words did not run yet.
- **New: the top 512 B of every 2 KiB in the packet block (`0x600–0x7ff`,
  `0xe00–0xfff` of each 4 KiB page; 16384 words over `0x60640000–0x6067ffff`)
  is not memory.** Every address reads the same base pattern (even words
  `05c3d383`, odd words `3e3803de`) with a few bits flipping on each read. The
  gap probe only read the first 256 B of each page and missed it.

### The flickering packet-block range is read noise, not a signal

`work/rtos-exp/pktcap/pktcap` (Linux, `/dev/mem`, read-only) with the RTOS dead:
- 4.7 M reads/s (212 ns per read). One address: 207 distinct values in 200 k
  reads, a value change on 86 % of reads.
- The flipping bits are fixed positions with steady probabilities (word 0:
  bit 5 p=0.46, bit 28 p=0.23, bit 2 p=0.15, …), **independent of each other**
  (correlation ≈ 0) and **white**: lag-1…64 autocorrelation ≤ 0.04. Only a slow
  drift of the probabilities shows (strongest: a ~180 Hz component on one bit).
- Same pattern at every address, so it is not per-address storage.
- **[I] Verdict:** a read of an unpopulated or power-gated SRAM bank whose sense
  amplifiers return a retained bus value plus thermal noise. The slow drift is
  supply/temperature coupling. It carries no RF information; not I/Q.

## Analog FM video by slope detection on the AGC gain index (2026-12-09)

A different route from looking for raw samples. Setup: an analog VTX on 5917 MHz
(R8), goggles with `sdk_obs` live.
- **Retuning from registers works.** With IRQs masked, writing the same PLL
  word to all five active LO slots (`0x0d0`, `0x0d4`, `0x0d8`, `0x0e8`,
  `0x0f8`; `tools/lo_word.py`) moves the receiver: sweep energy `0x528`
  reads −51 dBm at 5917 MHz and about −89 dBm (floor) at 5500 MHz. Records:
  `work/rtos-exp/live/tune.*`.
- **The AGC words follow the carrier.** `0x408–0x410` (mirror `0x608–0x610`)
  hold one 6-bit gain index per chain (`0x3f00` fields). Tuned to the VTX it
  changes on about 50 % of 130 µs read passes, against 5 % off-channel.
- **Video line rate in the gain index.** `bbcap` (Linux, `/dev/mem`, 3.8 M
  reads/s with timestamps) read `0x6068040c` during 500 ms `sdk_obs ... quiet`
  holds (the RTOS only spins, so the bus is free). With the LO 8 MHz below
  the carrier (5909 MHz) a 15734.5 Hz line (NTSC 15734.26 Hz) is ~3000× above
  the local noise floor through the whole hold, with harmonics. 5917 (on the
  carrier) gives ~400×, and 5500 and the unheld searching radio give none. Field
  folding finds a 263.95-line period (≈ NTSC 262.5).
- **Raster.** Folding at the line rate gives a line-locked raster
  (`work/rtos-exp/slope/5909_*.png`, `raster.py`, `field.py`): the horizontal
  blanking lines up in every row, and consecutive fields share a coarse
  vertical structure. Limits: the gain index updates only every ~5.4 µs
  (about 12 samples per line), it is 6-bit and loop-filtered, and it freezes for
  stretches of ~25 lines (flat bars). Picture content is not validated yet.

### Continuous capture without freezing the RTOS: pin the receive LO from Linux

Holds only work when the receiver happens to be mid-measurement when frozen;
later holds froze the AGC too (`slope/s3`, `s4`). The stock `bb_fs_restart 1 N`
(N = (F−5000)/10) did not park the receiver (`slope/s5`).

**What works:** the firmware keeps running, and `bbcap OFF N 0 PIN MASK`
(`work/rtos-exp/pktcap/bbcap.c`) rewrites LO slots to PIN before every 32
reads. With the LO pinned 8 MHz off the carrier, the NTSC line tone is present in
every 50 ms chunk for as long as the capture runs (`slope/s6`, `slope/sc`; 2.4 s
captures). Unpinned or at 5500 MHz there is no tone.

- **Slot `0x0d8` is the receive LO.** Pinned alone it gives the tone; `0x0d0`,
  `0x0d4`, `0x0e8` and `0x0f8` pinned alone give nothing (`slope/sl`).
  `0x0f8` is read by `phy_power_update_pwr_ctl`. While all five slots were
  pinned, the user's analog goggles heard the VTX audio being drowned out:
  **[I] the goggles' own transmissions were moved next to the VTX.** Pin only
  `0x0d8` (MASK 4).
- **Picture content confirmed (vertical).** The scene was a white card over the
  top ~40 % of the frame, dark below, with OSD text at ~70–80 % height
  (`slope/skyzone_reference.png`). Folding 2.4 s at the measured line rate
  (15734.53 Hz) into a 525-line frame and cropping one field from the vertical
  blanking (`recon.py`; `card_field.png`) gives the same picture in two
  independent captures: bright top ~40 %, the darkest band at the white/black
  edge (AGC overshoot), lighter below, and a thin bright line at ~73 % height
  (the OSD text row, brighter where the text is).
- **Not yet:** horizontal detail. The gain index updates every ~5.4 µs, is 6-bit
  and is AGC-filtered (edges high-passed).

### Better pictures (2026-12-09, later)

- **Four gain fields, one per RX chain**: `0x408` bits 24–29 (strongest),
  `0x40c` bits 24–29 and 8–13, `0x410` bits 8–13. They update together every
  ~5.7 µs (correlation 0.97–1.0, same read), so summing them adds amplitude
  levels but not time resolution (`bbscan agc`, `slope/cand`).
- **No register speeds up the gain loop.** `bbtry` wrote all-ones and then zero
  to 166 non-deny words below `0x400` (firmware running, RX LO pinned). Update
  counts ranged 100–1600 per 30 ms with the firmware's step duty and never
  exceeded that ceiling (`slope/try.out`).
- **Best offsets: −12 MHz (5905) and +10 MHz (5927)**: about 2× the line
  energy and harmonics of ±8 MHz (`slope/off`). They sit on opposite filter
  slopes: cross-correlating their frames needs a sign flip (corr 0.53–0.64
  across four 2.5 s captures).
- **`recon2.py`**: sums the four chains, refines the line rate per capture
  (15734.534–15734.538 Hz), folds into a 525×192 frame, aligns the captures
  (2-D circular correlation, with the sign flip), finds vertical sync (a sharp
  row feature every 262–263 rows) and interleaves both fields.
  `slope/recon2_final.png` shows the white card area and a slanted lower edge,
  brighter on the right where the reference photo has the lamp glow: the
  first horizontal detail.

### Live viewer on the goggles screen: `avlive` (2026-12-09)

`work/rtos-exp/slope/avlive.c` (static ARM binary, runs from `/tmp/wo`, root):
`avlive PIN SIGN SECONDS [DRAW]`, e.g. `avlive 0x8888c862 -1 180` (VTX 5917, LO 5927).
- **Capture thread on CPU 2:** pins only `0x0d8`, reads `0x408` and `0x40c`, and
  logs every change of the three-chain gain sum as (CNTVCT tick, value)
  (~120–600 k events/s).
- **Render thread on CPU 1:** locks the line rate (fold-variance search, 0.5 s),
  the horizontal phase (the lowest-variance-across-rows 1/6 of the line = the
  blanking) and vertical sync. It re-tracks every 0.25 s and fills a 48×240 field
  from each field's own events (a value counts for ≤ 12 µs after its update;
  missed cells keep the previous field). It draws 640×480 ARGB into the shown
  `/dev/fb0` buffer, under the stock UI. It restores `0x0d8` on exit.
- **Measured:** ~37 drawn fields/s (draw-bound), 46–48 % of cells filled per
  field (the receiver is idle ~1.6 ms per 7.1 ms during the goggles' TX slot),
  and the line rate locks at 15734.50–15734.55 Hz.
- **Gotchas:** CNTVCT has a different offset on each core (take all stamps on one
  core). Fields are 262.5 lines apart, so take the phase from the absolute line
  position, not from the field start (otherwise every other field is shifted
  half a line). Double `fmod` over 100 k events takes seconds on the A7:
  precompute.
- `slope/goggles_screen_live.png`: a framebuffer grab during a run.

**Latency fix (same day):** v1 queued every gain change and rendered on one A7, so it fell
seconds behind (user saw ~5 s lag). v2: the capture thread (CPU 2) maps each read straight
to its cell with the published timing (double-buffered params) and writes the raw gain sum
into a 48×240 byte image. The render thread (CPU 1) only paints it (integer LUT, ~9 ms per
640×480 paint, ~130 paints/s). A tracker thread (CPU 0) re-locks phase, vsync and levels
every 0.25 s (~140 ms of work, off the draw path). Lag is now ≲ one paint plus the panel refresh.

### Sharper picture, goggles' own TX slot (2026-12-09, evening)

- **[C] Gain-loop response.** A fit of the folded sync pulse (3 captures) gives an ~8–10 µs
  averaging window plus a 3–6 µs lag. Not slew-limited: steps of up to ~12 in one update.
  Inverting a partial-correction loop, u_k = g_(k-1) + (g_k − g_(k-1))/α, narrows the
  sync FWHM from 9.0 to 7.3 µs at α ≈ 0.5–0.6 (the floor set by the 5.1 µs update step).
  `avlive` v3 applies α = 0.55 per update and interpolates linearly between updates
  (args: `ALPHA`, `PERSIST` for optional field blending).
- **[C] Ceiling:** about 10–12 independent samples per active line per field (~100 kHz).
  Colour (3.58 MHz subcarrier) is far above that: **no colour through the AGC path**.
- **[C] Other `0x408`/`0x40c` bits** (b2, b1/b0 of `0x408`) change ~40×/2 s: slow status, no video.
- **[C] The super frame is hardware registers**, not a firmware table: entry bytes at
  `0x040`–`0x05f` (bits 0–4 type, 5–6 dir: 0 idle-T, 1 recv, 2 send, 3 idle-R, bit 7 = end),
  user at `0x060`+, durations `0x0a0` low16 ×0.16 µs (BR), `0x0a4` high16 ×0.32 µs (SLOT).
  Stock: `17 51 76 33 76 35 80` = RT_SW, **BR SEND 1137 µs @ 5841.5 MHz**, TR_SW,
  SLOT RECV 5525 µs, TR_SW, SWEEP 200 µs; frame 7.163 ms = the 1.64 ms receive gaps.
- **[C] Durations can be changed live:** `0x0a0` = `0x1bc30200` (BR 81 µs) and `0x0a4` =
  `0xffff4373` (SLOT 20.97 ms) → frame 21.5 ms, gain loop active 99 % of the time, ~40× less
  TX time. The frame engine keeps running; writing the originals back restores it.
  **Not yet verified that video still comes through** (tested after the incident below).
- **[C] Changing an entry's type/direction (`0x040`: BR `0x51`→`0x31`) halts the frame
  engine** (all BB words freeze; restoring the byte does not restart it). `rtcmd stop_bb;
  rtcmd start_bb` restarts the engine **but leaves the RF receive path dead** (log:
  `get rf-ctl-cfg failed`, `pad_num 4 is not set as gpio`; gain flat at noise whatever LO
  slot is pinned). Needs a power-cycle. Do not write `0x040`–`0x05f`.
- **[C] Correction after a clean boot:** a SLOT duration of `0xf000` (19.7 ms) **freezes the
  frame engine** (gain and LO words static; restoring `0x0a4` doesn't help; power-cycle).
  The earlier "keeps running" result was taken while RX was already dead. `0x8000`
  (10.5 ms, frame 12.1 ms) works: video present, line-fold variance 41 vs 36 stock, live
  63 % vs 57 % in the same 0.27 s captures. BR shortening is still untested on a healthy
  engine. `avlive` FRAME=1 applies only the 10.5 ms slot.
- **[C] Clean-boot frame tests** (`safe.sh`: apply, liveness check, capture, restore,
  liveness check; 0.27 s captures):

  | config | gain loop live | line-fold var | gaps |
  |---|---|---|---|
  | stock | 69 % | 35 | 1.64 ms / 7.16 ms |
  | BR 81 µs | 74 % | 38 | 0.58 ms / 6.11 ms |
  | BR 81 µs + SLOT 10.5 ms | 88 % | 56 | 0.58 ms / 11.07 ms |

  `avlive` applies the last row by default (FRAME arg 0 disables it) and restores
  `0x0a0`/`0x0a4`/`0x0d8` on exit (SIGINT/TERM/HUP; not on SIGKILL).
- **`avlive` v4:** both fields interleaved (480 lines; field order auto-detected), four
  chains (`0x410` bits 8–13 added), motion-adaptive cell filter (blend 96/256 below a change
  of THR=40, replace above), horizontal unsharp mask, 960×720 output built per line in RAM and
  copied to the framebuffer (~54 paints/s). `AVLIVE_STREAM=1` writes the picture to stdout
  (`AVF0`, u16 w, u16 h, 40×480 grey) through a one-slot writer thread; SIGPIPE ignored, so a
  closed reader ends the run with the registers restored.
- **Preview monitor on the PC:** `work/rtos-exp/slope/avpreview.py GSSH [PORT]` starts avlive
  with the stream and serves MJPEG at `http://localhost:8765/` (~24 fps measured).

### Picture breakup fixed: phase-locked timing (2026-12-09, night)

- **[C] Cause:** every tracker pass re-estimated the line rate and recomputed line numbers from the
  start of the run, so a 0.01 Hz change minutes in moved the absolute line count by several lines:
  horizontal phase jumped up to half a line and vertical sync moved 1–2 rows per pass (moves > 4
  rejected), throwing the fields out of place.
- **[C] Fix (`avlive` v5):** `reanchor()` keeps L(t) continuous (anchor at the newest event, L mod 525);
  each pass measures the blanking phase error e and applies h0 += 0.5·e, fl −= 0.15·e/dt; vsync
  moves only when two passes agree. 40 s on hardware: |e| ≤ 0.021 line (one 1/96 bin), line rate
  15734.523–15734.533 Hz, no vsync move.

### Colour: needs a sample tap, and there is none (2026-12-09, night)

- **[C] Through the gain loop: impossible.** NTSC chroma is a 3.58 MHz subcarrier; the gain words
  update every ~5 µs and average ~8–10 µs (≈ −40 dB at 3.58 MHz, and sample timing is far coarser than
  the 280 ns subcarrier period, so even coherent averaging over many frames cannot recover hue).
- **[C] Precedent:** AnalogAscention decodes NTSC/PAL colour on the AR8030 from per-chain tap registers
  (`0xe78`, `0xe74` high half): complex 8-bit I/Q, 11.2/22.4/44.8 MS/s behind a filter code in the analog
  step's receive word (`0x9f8[10:8]`), read at 8.7–16 M reads/s. The tap is live during the analog
  measurement step, which they stretch to the whole frame.
- **[C] AR9201 equivalent tested:** the measurement step is the SWEEP entry (type `0x15`, duration
  `0x0b0` low16 ×0.16 µs, stock `0x04e2` = 200 µs). Stretched to `0x4000` (2.6 ms, 27 % of the frame;
  engine stayed alive, restored), `tapscan` read all 512 words 9 600 times in 2 s (209 µs per sweep):
  **only the gain words `0x408`–`0x410` (and mirrors) changed**, the same as stock
  (`slope/ts_base.txt`, `slope/ts_long.txt`). Together with the earlier sweeps, static MMIO scan and
  DMA dumps: no CPU-visible sample tap exists on this AR9201, so colour is not reachable in software.

### More bandwidth from the gain loop? No control found (2026-12-09, night)

All tests: write, liveness check, 0.5 M-read capture, restore (`multi.sh`/`agcprobe.sh`, every run
restored alive). Metric: gain update period and folded sync width (`agcan.py`).
- **[C] The gain loop updates every 5.164 µs on all chains at the same instant** (offsets ≤ one read).
  No stagger to interleave.
- **[C] No tested word changes the period:** `0x17c`, `0x184`, `0x188` (incl. the `0x280` field),
  `0x18c` (bytes 1–3; byte 0 is the AGC target, 0x29 near / 0x52 far, `sky_agcGainToggle`),
  `0x190`, `0x198`, and the RX-user bandwidth code (bits 24–26 of `0x150/0x158/0x160/0x168` and
  `0x170/0x178/0x180`, written by `phy_sys_config_update_slot_bw`; stock 4, tried 2, 3, 5). Sync width
  and edge time move only within capture-to-capture scatter.
- **[I]** The update block is fixed in hardware; ~100 kHz luma is the ceiling of this method. Colour
  (3.58 MHz) stays out of reach without a sample tap.

### Picture processing for flight (avlive v6)

Interleaved A/B in one run (`AVLIVE_AB=1` alternates every 15 streamed frames, tag `AVF0`/`AVF1`):
- Vertical gaussian over ±4 of the 480 lines (`AVLIVE_VRAD`): line streaking 11.8 → 1.7, frame-to-frame
  noise 9.7 → 7.7 (grey levels). Horizontal resolution is ~12 samples per line, so this costs no
  visible detail.
- Per-line clamp to the blanking level, soft-thresholded (corrects only offsets larger than its own
  noise; meant for in-flight fading, untested in flight). Plain clamp added noise on the bench.
- Rows missed during the goggles' TX slots are filled from the other field's neighbours.
- Integer-only: 49 fps, worst draw 22 ms.

### Linux-side probe of the remaining radio-adjacent gaps (2026-12-09, night)

Tool: `work/rtos-exp/memprobe/memprobe` (prints each address before touching it, forked child pinned to
CPU 2, 2 s timeout). Logs: `work/rtos-exp/memprobe/r*.log`.
- **[C] `0x60600000–0x6060ffff` responds.** Live pages: `0x60600000` (counter-like small values),
  `0x60608000` (8 of 16 words changed within 1 ms), `0x60609000`; `0x6060a000–0x6060f000` read
  `0x00000110` everywhere. Not yet characterised.
- **[C] `0x60611000–0x6061ffff`:** the CPU-config block mirrored every 4 KiB.
- **[C] `0x60620000–0x6062ffff`:** the AXI DMA, ID `3130312a` (1.01a) at `+0x08`, alternating with a
  page reading `01f81f80` at `+0x04`. Only words `+0x00–0x1c` were read.
- **[C] `0x60636000` hangs the whole SoC** (not just the reading core; SSH and RNDIS drop). Needs a
  power-cycle. Do not read it again. `0x60637000–0x6063ffff` remain unprobed.
- **[C] Second boot, same tool:** `0x60600000` words `+0x14`/`+0x1c` are a fast free-running
  counter (uniform 11-bit values, white, low bits biased, no line-rate content: fold 0.0003 vs 0.0002
  noise). `0x60608000` is slow status. Not samples.
- **[C] Empty space faults cleanly (SIGBUS in the child only):** `0x606b0000–0x63ffffff` at 64 KiB
  steps, nothing responds. `0x60210000–0x60250000` also abort.
- **[C] `0x60100000–0x601fffff`** reads `0x490` everywhere (a register repeated); `0x60200000` reads 7.
- **[C] `0x60260000` hangs the whole SoC** (second hang, power-cycle). So far, hangs mark blocks that
  exist but are clocked/powered off: `0x60260000`, `0x60636000`, `0x606a0000`.
- **[C] Sweep run 1 (`memprobe/sweep.sh`, resumable):** `0x60200000–0x602fffff`: only `0x60200000`
  answers (rest aborts cleanly, `0x60260000` skipped). `0x60400000–0x604fffff`: the system-control
  block, a 256 KiB register set mirrored at `0x60440000`+ (all static). `0x60600000–0x60635fff`: as
  before; `0x60630000` display, `0x60634000` static. **`0x60637000` hangs the SoC** (third hang): the
  `0x60636000` block spans at least two pages; the rest of `0x60636000–0x6063ffff` is skipped.
- **[C] Sweep runs 2–4 (with a PC-side ping watchdog, `memprobe/gwatch.sh`):** `0x40000000–0x40bfffff`
  low peripherals, all respond, static; **`0x40c00000` hangs**. `0x40c10000–0x40ffffff` zero;
  `0x41000000+` and `0x47000000–0x4fc00000` read `a5a5a5a5` fill; `0x42000000` is the MMC controller
  (DT `mmc@42000000`) mirrored every 64 KiB, values change between reads (FIFO/status; now skipped);
  `0x43/0x45/0x46` static; `0x44` a repeating 4-value pattern. **Hang near `0x4fc10000`.**
  `0x60638000` also hangs (the `0x60636000` block, read by a resume bug; fixed). No sample-rate data
  anywhere so far.
- **[C] Sweep complete (2026-12-09, 19:45).** `0x65000000–0x6fffffff`: 2816 probes, all clean aborts
  (empty). Hangs (switched-off blocks, never read again): `0x40c00000`, `0x50000000`, `0x50010000`,
  `0x51000000`, `0x51010000` (rest of `0x5xxxxxxx` skipped as one window), `0x60260000`,
  `0x60636000–0x6063ffff`, `0x606a0000–0x606affff`, `0x64000000` (rest of `0x64xxxxxx` skipped, holds
  the DT media peripherals). **No CPU-readable region anywhere in `0x40000000–0x6fffffff` carries
  sample-rate data.** The only unread candidates are the switched-off blocks; reading them needs their
  clock/power enabled through the system-control registers (`0x60400000`, writes, untested).

### Forcing a faster gain loop: register sweep (2026-12-09, night)

`tools/analog/bbsweep.c`: with the RX LO pinned and the firmware running, flips one bit (or sets
every value of a field) for 30 ms, measures the gain updates (four-chain sum, grouped within 1.5 µs:
count, median interval, intervals under 4.2 µs), restores, and prints `@OFF BIT` before each write so a
hang is attributable. Refuses the frame program, `0x1f8`, the LO slots and the transmit/power/RF-chip
words.

- **The update period never changed.** About 1,600 single-bit trials over `0x10c`–`0x1f4`, every value
  of `0x100` bits 0–7, 8–15 and 16–19, of `0x150` bits 0–7, `0x120` bits 0–7 and `0x11c` bits 24–31:
  whenever the loop ran it updated every 5.33 µs. Values either left it alone, slowed it (10 µs,
  25 µs, 56 µs, once per frame) or stopped it.
- **5.333 µs = 256 samples at 48 MHz.** The AGC measurement window looks fixed in hardware; no
  register shortens it.
- **`0x100`** is the gain loop's enable/mode word: many values stop it or slow it to once per frame,
  and all recover on restore. **`0x150` bits 0–7** (stock `0xc4`) also gate it.
- **`0x150` bit 31** gives about 1.65× larger gain steps per update (5 of 5 at 100 ms), but holding it
  about 4 s froze the whole radio (gains and the `0x528` energy word static, restoring the register
  doesn't help): power-cycle. Most likely the start of a fault rather than a usable gain setting.
- `0x144`–`0x14c` and `0x1a4` are per-chain front-end/gain bytes written by the firmware
  (`8a065f14`, `8a065288`), not interface clocks.
- **Staggering the chains does not work** (`tools/analog/chainph.c`). If the four chains' 256-sample
  windows could be offset, their sum would give a sample every ~1.3 µs. Measured: each chain's gain
  changes land either together with chain 0 or about 1 µs before it (a fixed skew; chain 3 mostly the
  latter). Pausing the loop for 1–50 µs (`0x100` stop values, bit 0), and gating `0x150`/`0x158`/
  `0x160`/`0x168`, left that pattern identical to within 1 %. One shared timer drives all four chains,
  and it restarts with the radio's slots (no stable phase over 100 ms).

### The gated block next to the radio (0x606a0000): empty (2026-12-09, late night)

- **`0x60634000` is a clock-enable register.** Stock `0x100`; `ar_bb_init` sets bit 8 (baseband)
  first thing. Only bits 0–9 are writable. Writing `0x3ff` is harmless to the running system.
  (Correction, 2026-12-10: bit 8 is indeed written on the BB-init path (`FUN_8a0775fc`), but the
  rest of `0x60634xxx` is the **video VPU** clock block, not the radio — see *Overclocking the
  baseband sample clock*.)
- With `0x3ff` set, reads of `0x606a0000`–`0x606affff` (all 16 pages) change from a whole-SoC hang to a
  clean bus error. `0x60634004`/`0x60634008` (3-bit fields, stock 4: dividers, not resets) cleared or
  set, and every off bit in the block-enable words `0x60630000`–`0x6063001c` switched on (one word at a
  time and all at once), left it a bus error. The system stayed up throughout; everything restored.
- **Reading:** the earlier hang was the clock-gated interconnect segment, not a device. With the segment
  clocked, `0x606a0000` answers exactly like the empty neighbour `0x606b0000` (bus error): there is no
  device there. (`0x60690000` below it is readable and returns `0x77090200`, the value of baseband
  `0x100`: a mirror of the radio registers, not a new block.)
- `0x60636000`–`0x6063ffff` still hangs the SoC with `0x3ff` set (power-cycle). The other gated regions
  are not radio-side: `0x40c00000` is the QSPI flash controller (never touch), `0x64xxxxxx` is the
  camera/video cluster, where the CEVA DSPs are controlled from `0x64570000` (`ar_dsp_bootup`: sys
  `+0x302c` enable, `+0x3020 + core*0x100` reset). The V1 has no DSP firmware, and nothing routes radio
  samples there.

## Overclocking the baseband sample clock (2026-12-10)

Idea: the 5.33 µs AGC window is 256 samples at 48 MHz, and no baseband register shortens it, so the
remaining lever is the sample clock itself. Question: is there a SoC register that feeds the
baseband ADC sample clock?

**Result: no.** Every candidate in the SoC clock controller (`0x60630000` block) and the adjacent
`0x60634xxx` block was measured or ruled out: `0x60634xxx` turned out to be the video VPU clocks,
the loader programs only GPIO pads, the RTOS clock framework has no ADC clock id (and its DT node
is absent), and the only SoC field that touches the gain loop at all stalls it. The sample clock is
internal to the AR9201 baseband. Data below.

Tool: `work/rtos-exp/pktcap/clkagc.c` (new). Pins the RX LO like bbsweep, writes one candidate value
to a target register (mmap, like devmem — `/dev/mem` pread/pwrite EFAULTs here), measures the gain
loop for 100 ms (identical grouping/median to bbsweep), restores the original value and verifies
readback, and prints `@ADDR=VAL orig` before every write so a hang is attributable. After the
incident below it refuses any target outside the clock controller (`0x60630000`–`0x60635ffc`,
4-byte aligned). Stock baseline with the VTX live at that point: **med 5388 ns** (up 3765–4913 per
100 ms); re-baselined at 5340–5348 ns for the later sweeps.

### First attempt: `0x60634004`/`0x60634008` — no effect (block later ruled out as video)

Writes to `0x60634004` read back as the low 3 bits only, so the field is bits 2:0 (stock 4). Each
row: value written, readback, median gain-update interval in ns.

| value | readback | med (ns) | verdict |
|---|---|---|---|
| (stock 4) | — | 5388 | baseline |
| 1 | 1 | 5388 | no change |
| 2 | 2 | 5384 | no change |
| 3 | 3 | 5384 | no change |
| 5 | 5 | 5388 | no change |
| 6 | 6 | 5388 | no change |
| 7, 0 | — | not measured | run interrupted, see below |

`0x60634008`: the low bits are read-only (writes did not take effect). The run died on the incident
below before values 7/0 and the rest of `0x60634008` were measured; static analysis afterwards ruled
the whole block out (next subsections), so completing the table was not worth another power-cycle.

### Incident: mistyped argument → write to physical `0x7` → SoC hang

The first sweep command carried a duplicated `0x60634004` token, which shifted the (address, value)
pairs. The tool executed exactly what it was given: it wrote `0x60634004` into `0x60634004` (harmless:
readback `0x4`, restored), then attempted an **unaligned word write to physical `0x7`** (original
value `e59ff014`, an ARM instruction encoding — plausibly the exception-vector/boot alias region).
The SoC hung immediately: SSH and RNDIS gone, ping 100 % loss. Power-cycle required.

Lessons applied: `clkagc` now validates every target (4-byte aligned, clock-controller range
`0x60630000`–`0x60635fff` only, everything else refused), and long argument lists get counted before
running. The write itself is RAM-only state; a power-cycle restores the region.

### `0x60634xxx` is the video VPU clock block (2026-12-10)

After the power-cycle the block was identified from the RTOS exports instead of being swept further:

- `FUN_8a1dbb60` writes `0x6063400c = 0x124bfff` (PLL trim; matches the live value) and is called
  from `FUN_8a1ff328` alongside `ar_video_hevc_boot_vpu`/`ar_video_avc_boot_vpu`.
- `FUN_8a1dc0e8` (the `ar_video_avc_power_on` path) writes `0x60634010`; `FUN_8a1dc774` writes
  `0x60634014`; `FUN_8a039c24` RMWs `0x60634018` through the same divider setter `FUN_8a016dc8`
  that `ar_video_hevc_exe_change_clock`/`_clock_gate` use for the VPU clocks.
- **No RTOS function writes `0x60634004` or `0x60634008` at all** — they are boot-default VPU
  dividers, which is why every value read back but changed nothing.
- The earlier "baseband clock enable" framing for this block was wrong (the `0x60634000` bit-8
  caveat above is the only radio-side use).

**[C] `0x60634xxx` does not feed the radio sample clock.**

### Loader: pads only, no radio clocks (2026-12-10)

Lead 2 from the old list — the loader's `sdc_pll_state`/`bb_state` tables — is closed. The loader
(`work/gnd_extracted/loader.bin`, ARM payload at file offset 0x40 → VA `0x30010000`) was swept for
MMIO writes with capstone (`work/rtos-exp/pktcap/ldr_recs.py`, `ldr_sdc.py`; note capstone linear
sweeps misalign at literal pools — function boundaries verified via raw-word hexdump + BL targets):

- **Full census: only 15 words in `0x606xxxxx`.** The loader never touches `0x60634xxx`,
  `0x60680xxx` or `0x60636xxx` — no radio or video clock programming at all.
- **The record writer at `0x300123ec` is fully decoded:** 12-byte records (bank, index, reg_idx,
  shift, width, value), read-modify-write of the field `[shift, shift+width)` into
  `reg_table[reg_idx]`, bound 0x31 = 49 records. The record table at `0x3003e530` holds 49 valid
  records writing only `0x60633110`/`0x60633114` — GPIO pad mux/drive. The ~62 state names at
  `0x3003d46c` (including `sdc_pll_state`, `bb_state`) have no code references: vestigial debug
  strings.
- **`0x60630034` lead closed** (SDHCI): the function at `0x3002570c` (50 MHz literal at
  `0x300257d4`) is only called from a no-op stub and has no pointer refs. The live value
  `0xffffc007` matches that dead path's reset default.
- The loader's ADC-block leaf fn `0x30012130` writes pad `0x6063304c = 0x0691a468` and the
  `0x60632000` ADC block (`+0xa8 = 0xe0`, `+0x40 = 0xc0`, `+0x38 = 0`). The RTOS has zero
  references to `0x60632000/038/040/054/0a8`, and the live values differ (`0x60632038 = 0x6`,
  `0x60632040 = 0x8c`, `0x606320a8 = 0xe0`; captured with `memprobe`, `/tmp/opencode/clk/adc_cap*.txt`)
  → the BB firmware/auto-calibration reprograms that block after boot. It is not a boot-time
  sample-clock setting we can borrow.

### RTOS clock framework: no ADC clock id, DT node absent (2026-12-10)

- `ar_clk_init` (`0x8a0177cc`) parses the DT node compatible `artosyn,clock-setting`
  (`s_artosyn_clock_setting_8a403494`) into a 20-slot rate table at `0x8a49fa54` (0x50 bytes,
  zeroed first), and returns early leaving the table empty when the node is missing. **The node is
  not in any embedded DTB**, so the clock tree runs at hardware/loader defaults and no rate is
  programmed for any radio clock.
- The divider setter `FUN_8a016dc8` was fully decoded — the authoritative clk_id → register/field
  map (`work/rtos-re/export/func/8a016dc8.c`). Field values are divider **codes**: lower code =
  faster. **There is no explicit ADC/radio clk_id in it.**
- The `0x60632a30/a34` + `0x6063213c/144` PLL-synth cluster is the **I2S sensor clock**
  (`ar_clk_set_i2s_clock_for_sensor`, `set_i2s_MCLK_2803`, fractional PLL/scaler `FUN_8a017a58`),
  and `rt5633_adc_enable` (`0x8a1a9c58`) is the Realtek audio codec over I2C. The `0x60632xxx`
  block leans audio/I2S, not the radio IQ ADC.

### `clkagc` minimal-step sweep: every writable divider field, one code faster (2026-12-10)

With the SoC map exhausted by static analysis, the hardware check was a minimal-step sweep: for
each writable divider field in the `FUN_8a016dc8` map, write exactly one divider code faster than
stock (`stock_code − 1`, one step at a time per the ≤25 % rule — a hang would mean that value is
the limit). Only codes the firmware itself uses were written. 11 candidates; each write is a full
32-bit word constructed as `(stock & ~mask) | (code << shift)` with asserts
(`/tmp/opencode/clk/gen_min.py`; an earlier generator bug that clobbered whole registers was caught
before any write). A no-op sanity run (stock word written back) confirmed the recipe first: med
5348, VTX locked, gain loop running. The sweep ran with the VTX live at LO `0x8888c862`; base med
5344 ns, final base med 5340 ns — **no hang, every write read back and restored**:

| # | field (clk_id) | code | readback | med (ns) | verdict |
|---|---|---|---|---|---|
| — | base | — | — | 5344 | — |
| 1 | `0x60630000`[3:0] (`0xffff0001`) | 9→8 | ✓ | 5348 | none |
| 2 | `0x60630000`[10:8] (`0xffff0002`) | 2→1 | ✓ | 5348 | none |
| 3 | `0x60630004`[2:0] (`0xffff0003`) | 2→1 | ✓ | 5344 | none |
| 4 | `0x60630004`[10:8] (`0xffff0004`) | 4→3 | ✓ | 5344 | none |
| 5 | `0x60630004`[18:16] (`0xffff0005`) | 4→3 | ✓ | 5340 | none |
| 6 | `0x60630004`[26:24] (`0xffff0006`) | 5→4 | ✓ | 5340 | none |
| 7 | `0x60630008`[3:2] (`0xffff000e`) | 1→0 | ✓ | 5340 | none |
| 8 | `0x60630008`[1:0] (`0xffff000d`) | 2→1 | ✓ | **0 (up 1)** | **gain loop stalls** |
| 9 | `0x60630038`[5:4] (`0xffff000a`) | 2→1 | ✓ | 5340 | none |
| 10 | `0x60630038`[13:12] (`0xffff000b`) | 3→2 | **rb = orig** | 5340 | write ignored |
| 11 | `0x6063003c`[4:2] (`0xffff0009`) | 1→0 | ✓ | 5340 | none |
| — | base | — | — | 5340 | — |

(`0x60630010`[3:2], clk `0xffff0008`, was skipped: stock is already code 0, the fastest.)

Two findings:

- **Every field that accepts a write leaves med at 5340–5348 ns — identical to baseline.** No SoC
  clock-controller divider speeds up the AGC loop. `0x60630038`[13:12] ignores writes entirely
  (readback = original): stock code 3 is a hardware reset default the firmware never touches (it
  only uses 0/1/2).
- **`0x60630008`[1:0] (clk `0xffff000d`) code 1 stalls the gain loop** — `up 1 med 0`, reproduced
  in two independent runs (the 100 ms sweep above and a 60 s re-run
  `./clkagc 0x8888c862 60 0x60630008 0xfffffff5`), recovering instantly on restore (base med 5340
  both times). So it is a real RX-critical clock field, but its only non-stock value freezes the
  loop rather than accelerating it. **Not an overclock lever.**

### Conclusion: the sample clock is internal to the AR9201 baseband

Stacking the evidence:

- bbsweep: ~1600 baseband register trials (`0x10c`–`0x1f4` and friends), the update period never
  changed; 5.333 µs = 256 samples at 48 MHz looks fixed in hardware.
- `0x60634xxx` = video VPU clocks; no RTOS writer exists for the divider fields tried.
- Loader: 15 MMIO words total, GPIO pads only; `sdc_pll_state`/`bb_state` are vestigial strings.
- RTOS: no ADC clk_id in the divider map; the `artosyn,clock-setting` DT node is absent; the
  `0x60632xxx` PLL cluster is I2S/audio; the loader's ADC-block writes are reprogrammed by the BB
  firmware after boot.
- `clkagc`: all 11 writable SoC divider fields, one code faster — no period change anywhere; the
  single loop-affecting field (`0x60630008`[1:0]) stalls it.
- Architecture: the V1 baseband is an **AR9201 with its own register block** (`BB+0x…`; the SoC-side
  window `0x60680600`–`0x60680fff` is never read on hardware), separate from the SoC clock tree.
  The radio's sample clock and AGC timers live there, behind the BB firmware.

**Highest stable setting: stock.** There is no faster sample-clock setting reachable from the SoC;
the AGC period stays at ~5.34 µs (48 MHz × 256 samples) at every candidate. Since no overclock was
achieved, there is no picture to verify with `avlive` — that stays a separate follow-up at the best
LO offset, independent of this track.

**[C] Negative result, well-supported.** The remaining path to a faster gain loop would be inside
the AR9201 BB firmware itself (or a BB register the bbsweep safety rules exclude), which is out of
scope for SoC-side MMIO work.

### RTOS firmware review: where could the gain-loop rate be set? (2026-12-10, static only)

- **[C] The RTOS never programs the gain-loop timing.** Its AGC code only reads the gain words
  (`0x408`–`0x410`, each chain's gain is the sum of two byte fields) and sets policy: target/gear
  (`0x18c` byte 0, near/far), the "aagc rssi gain" fields in `0x128`/`0x12c` (two presets), and
  config-file thresholds (`agcThdL/H`, `agcAvgCnt`, `BlockAgcThresh`, `agcSwitchThresh`) that steer
  host-side decisions, not the hardware window. `0x320`/`0x324` are written from the link's hash ID,
  not AGC.
- **[C] Never-tested territory: BB `0x200`–`0x3ff`.** `bbsweep` only covered `0x10c`–`0x1f4`. The
  boot table writes 124 words here (`0x200`/`0x300` look like page headers, `0x284`/`0x28c`
  `5d5c5b5a` look like gain tables, `0x260`–`0x270` like threshold ladders); 29 of them are also
  changed at runtime (`208 21c 230 274 27c 288 304 308 310 318 320 324 32c 330 338 33c 340 344 348
  34c 350 354 368 36c 370 37c 38c 390 394`). Static candidates for a "256 samples" field (a nibble of
  8 or a 9-bit 0x100; `308`/`340` are DMA addresses, not candidates): `218 250 254 25c 264 268 288 290 2a8 2ac 2b4 2bc 2d0 304 308 310 314 31c 330
  340 348 354 358 364 368 36c 37c 3d0`. Full list: `work/rtos-re/bb_p23_init.txt`.
- **Ready to run (needs the goggles):** `tools/analog/p23sweep.sh PIN [MS] [SKIP]` runs `bbsweep`
  with `BBSWEEP_P23=1` over `0x200`–`0x3ff`: the 26 candidates first, then the other boot-table words,
  runtime-written words last. Refused: page headers `0x200`/`0x300`, DMA buffer addresses
  `0x308`/`0x340`, link hash ID `0x320`/`0x324`. Same metric: gain update period. If nothing there either,
  the window is fixed silicon and ~12 samples/line is final.

### Hardware results, 2026-12-10 evening

- **[C] `p23sweep` over BB `0x200`–`0x3ff`** (102 words, 3,248 single-bit trials at 30 ms, log
  `work/rtos-exp/slope/p23sweep_run2.log`; the first run hung the SoC somewhere after `0x31c` bit 16,
  log lost, the resumed run did not hang): **the gain-loop median stayed at 5.36 µs in every trial.**
  The one flag, `0x3f8` bits 6/23 ("fast" 63 vs 5), was noise: repeated at 200 ms the baseline
  itself scatters 26–72.
- **[C] No second timer in `0x400`–`0x5fc`** (`tools/analog/wordph.c`, every word read against
  `0x408` for 40 ms with the LO pinned): only the gain words change; their off-phase changes are
  other chains' bytes of the same update.
- **[I] RX bandwidth code** (bits 24–26 of `0x150/0x158/0x160/0x168`, stock 4): the firmware's RX
  slot-time table (`phy_slot_rx_time`) gives code 5 half the slot length of code 4 (`0x0a4` upper
  `0x22f2` vs `0x4373`), so 5 = twice the bandwidth. `tools/analog/bwtest.sh` set code 5 and
  pulsed the BB reset (`BB_CTRL` bit 0, as `phy_system_reset`): the code held, but the gain loop
  only slowed (median 10.6–15.6 µs between changes), recovering on restore. Partial switch only:
  the firmware's full path (`slave_capture`: slot times, TX bandwidth, RF-chip setup, slave reset
  hold/release) was not reproduced. The full test is `rtcmd slave capture ...` with bw 5.
- **[C] Full firmware bandwidth switch: no faster AGC.** `rtcmd slave capture 1 5927 5 6 4 5 0 0 0 0`
  (args: band, freq, slot bw, trx mode = `0x150`[18:16], `0x150`[2:0], `0x150`[13:11], 4 mac bytes;
  stock band 1, bw 4) switched the radio for real: `0x0a4` = `0x22f2` (half the RX slot), `0x150` =
  `0xB506A8C4` (bw 5, bit 31 set and held for minutes without the earlier freeze), log
  `slot_bw 5, get bw 5`. `slave capture end` did not restore it (power-cycle). `tools/analog/gainhist.c`
  (interval histogram of the four-chain gain sum, 300 ms, `work/rtos-exp/slope/bwcapture.log`): peaks at
  5.2, 10.3, 15.3, 20.5 µs and nothing at 2.67 or 8.0 µs. **The AGC window stays ~5.2 µs at double
  bandwidth**: it is fixed in time, not 256 samples of a clock that follows the bandwidth. With the
  register sweeps, the clock-divider sweep and this, every software lever on the update rate is now tested.
- **[C] RF chip registers: no effect on the AGC rate.** The RF chip's 128 boot values come from
  `/local/factory/baseband/bb_factory_cfg.json` (`bb_rf_config/rf8003s_init_reg`; the same file holds the
  baseband modes: `slot_bw` 4 = 20 MHz stock, 5 = 40 MHz). `tools/analog/rfsweep.sh` flipped every bit of
  RF chip 0's registers `0x01`–`0x7f` except `0x40` (1,008 trials via `rtcmd write_rf_reg 0`, writes
  verified by readback, each restored), timing the gain updates with `gainhist` (SUMMARY): the median
  stayed at ~5.1–5.4 µs with no counts at 2.7/8.0 µs, and the loop never even slowed or stopped
  (`work/rtos-exp/slope/rfsweep.log`, `tools/analog/rfsweepan.py`). The AGC window is set inside the
  AR9201 baseband and no register, boot config or mode reachable from software changes it.
- **[C] Never-swept baseband words, part 1** (`BBSWEEP_P0=1 bbsweep`, log `work/rtos-exp/slope/p0sweep.log`):
  `0x060`–`0x09c`, `0x0a8`, `0x0ac`, `0x0b8`, `0x0bc`, `0x0c4`, `0x0c8`, `0x0cc`, `0x0fc`: no trial below the
  5.33 µs median. `0x060` bits 12–14 and `0x0b8` bits ≥ 20 stall the loop (recovering on restore).
  **`0x104` bit 0 stops the gain loop until a power-cycle** (restoring the bit does not restart it); bbsweep
  now skips it. `0x104` bits 1–31, `0x108`, `0x128`, `0x12c`, `0x1a4`, `0x1fc` were measured with the
  loop already dead: to be redone.
- **[C] Never-swept baseband words, part 2** (after a power-cycle; `work/rtos-exp/slope/p0sweep2.log`):
  `0x104` bits 1–31, `0x108`, `0x128`/`0x12c` (the aagc preset words), `0x1a4`, `0x1fc`: 191 trials, none
  below the 5.36 µs median, no counts at 2.7 µs. (The `0x1a4` "faster" flags come from a bad baseline
  sample: 17 updates in that window, every trial after it back at 5.36 µs.) Only slowdowns: `0x12c` bits
  28/29/31 and `0x1fc` bit 20 (one update in two missed, so 10.2 µs). The loop was healthy at the end.
  Every baseband word that software can safely write has now been bit-swept.
- **[C] Frame program `0x040`–`0x05c`, first pass** (`BBSWEEP_FP=1`, `work/rtos-exp/slope/fpsweep.log`).
  Live values differ from boot: `0x040`=`33765117`, `0x044`=`00803576`, `0x048`=`14140000`,
  `0x054`=`00200000`, the rest 0. `0x040` bits 0–2 ran at the normal 5.36 µs; **`0x040` bit 3
  (`…5117`→`…511f`) stopped the gain loop until a power-cycle**. Every later trial was measured on a dead
  loop. bbsweep now skips that bit and, with `BBSWEEP_STOPDEAD=1`, stops at the first bit that kills the
  loop and prints the SKIP to resume from.
- **[C] Frame program, stopped.** After a power-cycle, `0x040` bit 4 (`…5117`→`…5107`) also killed the
  loop for good (`fpsweep2.log`). The firmware only ever writes `0x040` from a small set of byte codes
  (`76 35 33 17 53 51 31 80 79 00`: values `33765117`, `35765117`, `35763176`, `53173176`, `33763576`,
  `53173576`, `00803376`, `00805317`, `33803576` capture, `35765317` bb_ctl, `35767976` golden mode). These
  are per-slot TDD state codes, not timing values. Any byte outside that vocabulary hangs the state machine
  until a power-cycle, so bit sweeping here costs one power-cycle per trial and cannot reach a new AGC rate.
  The capture-mode schedule was already measured (5.2 µs). Golden mode (`ar_bb_goden_mode_open`) is a
  factory fixed-frequency RF test, also off the AGC path. **Conclusion: the ~5.3 µs AGC update period is
  fixed in the AR9201; no register, boot config, RF setting or frame schedule reachable from software
  changes it.**
- **[C] Golden mode and reset-latched settings.** Golden mode is the factory key
  `goden_config/enable` in `bb_factory_cfg.json` (0 on this unit); `ar_bb_dev_open` then calls
  `ar_bb_goden_mode_open(1)` in place of the normal link setup: fixed RF 5882.5/5880 MHz, RF reg 0x66=0x15,
  `0x0c0`[1:0]=2, frame program `35767976`, `0x060`=`66006644`, `0x0b8`=`3001023b`, `0x0bc`=`786f`,
  `BB_CTRL` `7f090201`→`7f090200`. Replayed live: **the gain loop stops entirely** (a fixed-gain test mode).
  **A baseband reset pulse (`BB_CTRL` bit 0 high then low) revives a stopped gain loop**, so loop-killing
  bits no longer need a power-cycle. `bbsweep` `BBSWEEP_RESET=1` pulses the reset after every flip and every
  restore, to catch settings the chip latches only at reset. `BB_CTRL` bits 1–31 under that mode
  (`rstsweep_ctrl.log`): nothing faster than 5.34 µs; bits 1, 2, 4, 19 stop the loop while set.
- **[C] Reset-latched sweep, first part (`rstsweep_all*.log`): `0x040`–`0x074`, ~440 trials, nothing faster
  than 5.34 µs.** The later "random" loop deaths were not caused by single bits. **The radio RTOS crashed**
  partway through: `ar_logcat` shows `crash at=<0x8a06dc48>`, a data abort on a NULL pointer (lr
  `0x8a068f5c`, in the MAC data task near `mac_data_ap_init`). That is most likely the MAC task tripping over
  a baseband reset it didn't expect. After that no reset revives the gain loop, and `rtcmd` stops answering
  until a power-cycle. So reset-after-every-flip sweeps carry a real chance of crashing the RTOS after a few
  hundred resets. Watch for the crash line rather than reading dead loops as kill bits.
- **[C] Reset-latched sweep, second part (`rstsweep_b.log`): `0x078`–`0x36c`, 160 words, 5,101 trials, with a
  baseband reset after every flip and every restore: nothing faster than 5.33 µs, no RTOS crash.** Bits that
  stop the loop even after a reset (dead twice): `0x100` bits 1/2/4/19, `0x104` bit 1, `0x11c` bits 28–31,
  `0x124` bit 7, and a few more (see `KILL` lines). **`0x370` bit 0 with a reset froze the whole goggles**
  (USB network gone, power-cycle needed). `0x370`–`0x3fc` remain untested with resets.
- **[C] Reset-latched sweep, last part (`rstsweep_c.log`): `0x370`–`0x3fc`, 1,151 trials, nothing faster;
  the loop was healthy at the end.** Together with the earlier parts, every sweepable baseband word in `0x000`–`0x3fc` has now
  been bit-swept both live and with a baseband reset after each flip (~6,700 reset trials): the 5.33 µs AGC
  period never moved.
- **[C] RF chip 1 (second AR8003S, `rtcmd write_rf_reg 1`, writes verified as `value2` readback):
  1,008 single-bit trials over registers `0x01`–`0x7f` except `0x40`, values from `rf_live_chip1_stock.txt`
  (`rfsweep_chip1.log`): nothing faster, median 5.12 µs throughout; only reg `0x7d` bit 5 thinned the
  updates. Neither RF chip affects the AGC period.**

### Outside the baseband: PLLs (2026-12-10, late)

- **Linux clock tree** (`/sys/kernel/debug/clk/clk_summary`): fixed-rate dummies only (300/150/24 MHz),
  so Linux programs no PLL and exposes no radio clock.
- **SPL** (`/dev/mtdblock*` read-only; same image as `gnd_extracted/loader.bin`, payload VA `0x30010000`)
  programs the PLLs. **CA7 PLL at `0x60610000`** (fn `0x30011dfc`): control word `+0` = `0x08006400`,
  multiplier in bits 15:8 (0x64 = 100 → "CA7 1 GHz"), post-divider `+0x28`[4:0]; sequence: set bits
  27/26 and 24 (bypass), write the multiplier, wait ~1000 loops, clear 24 then 26. A second identical
  block sits at `+0x80`. **CEVA DSP PLL at `0x64570000`** (fn `0x30011fbc`, same layout, 50 → 500 MHz). The NOC PLL
  routine prints via an indirect string and was not located.
- **`tools/analog/plltest.c`:** replays that sequence live on `0x60610000`, times the AGC with `gainhist`,
  restores. Multiplier 90 (−10 %): Linux CPU loop 167 → 185 ms (+11 %, so the change is real), AGC
  median 5.12 µs unchanged. Multiplier 110 (+10 %): AGC 5.12–5.38 µs, no speed-up. Restores were exact
  and the goggles stayed up. **[C] The A7 PLL does not clock the AGC.**
- Why everything misses: the 40 MHz bandwidth mode kept the 5.2 µs window, so the window is a fixed-time
  counter on a reference clock (likely crystal-derived), not tied to the sample rate or any PLL we can reach.
- **CEVA PLL `0x64570000`** (readable, control `0x08003200`, multiplier 50; `plltest_ceva.log`): multiplier
  45 (−10 %) and 55 (+10 %). Both took effect: the Linux loop moved 172 → 191 ms and 179 → 163 ms, so this
  PLL also clocks a shared bus/memory path. **AGC median 5.12 µs in every measurement.** Restores were
  exact and the goggles stayed up. **[C] Neither reachable PLL clocks the AGC window.**
- **[C] RF chip status registers are not a level tap.** `tools/analog/rfpoll.c` reads an AR8003S register
  straight over the RF SPI controller (DesignWare SSI at `0x60681000`: CTRLR0 `0x47`, BAUDR 2000; chip
  select = `BB_CTRL` bits 10:8, 5 = chip 0, 7 = chip 1, 2 = idle; same sequence as `rf8003s_spi_read`).
  At the stock baud a read costs ~270 µs. The registers that change between dumps (`0x3d`, `0x66`, `0x6a`,
  `0x6b`, `0x6d`–`0x6f`) hold still over 300 reads (`0x6a` = `0x38` every time; occasional 0/ff are bus
  collisions with the RTOS). That makes them calibration/lock status. The firmware itself only ever
  reads RF reg 0.
- **[C] The four gain chains update on the same tick.** `tools/analog/chainph.c` timestamps each 16-bit
  gain field (chains = `0x408` hi, `0x40c` lo, `0x40c` hi, `0x410` lo; `0x408` lo and `0x410` hi never
  change). Delays from the most active chain (`0x410` lo, ~28k changes / 300 ms vs 0.3–1.7k for the
  others) peak only at one poll loop (~1.5 µs, read-order artifact) and one period (~5 µs). No chain is
  staggered, so interleaving them gives no extra samples.

### Split tuning across the two RF chips (2026-12-10, late)

Goal: chip 0 on one filter slope (−11 MHz) and chip 1 on the other (+9 MHz), so their gain difference acts as a
balanced FM discriminator. VTX on 5917 MHz (NTSC); line tone measured per chain with `chainph` (`RAW=1`,
LO-slot pins, `ALT=` in-capture toggling every 100 ms, `C0CLR=`, `PRE=`) and `linegate.py` / `altgate.py`
(100 ms chunks gated on tone presence; the tone comes and goes over minutes, so back-to-back runs are unreliable).
- Tone at the LO: 5906 and 5926 MHz give 40–90× noise on all four chains; 5917 (on carrier) and ±20 MHz little.
- **Only slot `0x0d8` tunes the receive chains, and it tunes all four.** Toggling `0x0d0/0d4/0dc/0e0/0e4/0e8/0ec`
  off-channel inside one capture changes no chain (ratios 0.75–1.6, uniform across chains).
- **Chains pair up by RF chip:** clearing `0x0c0` bit 19 (set by `rf8003s_init` together with bit 18) stops
  chains 0/1 (`0x408` hi, `0x40c` lo; values freeze) while chains 2/3 keep following `0x0d8`. Bit 18 alone has
  no visible effect. Clearing bit 19 while holding `0x0d8` at 5906 and then moving it to 5926 does **not**
  park chains 0/1 at 5906; they stay dead. Restored on exit; loop healthy.
- The RF SPI protocol is 3 bytes: `0x80`/`0x00` (write/read flag), `reg<<1`, data, so the chip exposes only
  128 registers. Every RTOS frequency setter (`0x8a095d90`–`0x8a095ea4`, `0x8a0962c0`) only encodes the PLL
  word (`0x8a09584c`) and writes a baseband LO slot. **There is no software path that tunes one chip; the
  baseband pushes the same LO word to both in hardware**, and the PLL word does not read back from either
  chip's register file.
- **Chip 1 register sweep (`tools/analog/pllsweep.c`, `pllsweepan.py`; `slope/split/pllsweep.raw`):** LO pinned at
  5926 MHz, each chip 1 register written to `orig ^ 0xff` for 100 ms (rewritten every ms) against a 100 ms
  normal phase. **Chip 1 = chains 2/3** (pair B). Writes to `0x06`, `0x0f`, `0x11`, `0x15`, `0x19`, `0x1b`
  silence pair B only (`0x12` silences both pairs). Their read-back values (`00 00 c0 50 00 00`) are not
  bytes of the LO word (`0x4444c462`), so they look like RX enable/gain controls, not the PLL. After the
  `0x1b` trial, chip 1 stayed dead for the rest of the sweep even though every restore read back correctly.
  Rewriting `0x0b=00`, `0x12=00`, `0x1a=80`, `0x1b=00` (the pre-sweep values) through `rtcmd write_rf_reg 1`
  revived it (pair B SNR 2 → 47). **The PLL word is not in either chip's readable register file**, and no
  candidate behaves like a frequency control. Split tuning would need the write-only PLL register addresses,
  which neither the RTOS nor the readback exposes.
- **Long-exposure still (`tools/analog/still_recon.py`, `slope/still/ev01–20.bin`, ~100 s of a static
  scene):** samples binned by window start (1024 bins/line, ~72 per bin per row) and deconvolved per row.
  The update times are not on a fixed grid (±0.5 µs jitter), so colour is unreachable, and even/odd line
  splits are identical (no chroma leakage). The data also carry a timing ripple at 31 cycles/line, as strong
  in sync/blanking as in the picture. Two independent halves agree only on that line-locked artifact, not on
  row-specific detail, so the plain binned mean (a 5 µs-blurred image) is all that is trustworthy.
  **Negative: no full-resolution still.**
- **Independent static audit (Qwen, `work/qwen-agc/QWEN-AGC.md`, not told what was ruled out):** 32
  candidates, all gain level / LNA switching / telemetry / TX power: `0x18c` byte 0 target, `0x188` bit 31
  latch, `0x128`/`0x12c` presets, `0x144`–`0x14c` and `0x154+8k` per-chain bytes, `0x234` bit 6, the
  software LNA loop (`avgCnt`/`agcThdL/H` in RAM, main-loop averaging), external LNA GPIO 144, RF regs
  `0x35`/`0x45`. Every BB word it names lies in ranges already bit-swept for the update period. None
  touches the update timing. Spot check: `auxiliary_test`'s timer callback (`0x8a04c758`) only logs a string.
- **Decoder DMA buffers on an analog signal (`tools/analog/memsnap.c`, `slope/softbits/`):** the RX
  de-interleave (`0x308` → `0x30170000`), LDPC/HARQ (`0x340` → `0x30140000`) and `0x301b0000` buffers,
  10 × 128 KiB snapshots 200 ms apart in four states: RTOS searching, LO pinned 10 MHz above the analog
  VTX (5927), 9 MHz below (5926 word), and an empty channel (5500). DMA pointers confirmed live. **Not one
  byte changed** in any state, and the contents are byte-identical across states (stale data from an
  earlier digital link; `0x30140000` is all zero). The decoder writes only after it detects a digital
  slot, so an analog carrier never reaches DDR. Idea behind it: QPSK soft bits ≈ per-subcarrier FFT
  values. **Negative.**
- **Can the decoder be tricked into "seeing" a digital slot? (gate check):** `rx_br_end_isr` counts every
  broadcast-frame-end interrupt at RTOS RAM `0x8a4ac868`. Read via `rtcmd read_reg` + `ar_logcat`: it stayed
  at `0x4e595` (320,917, from earlier digital links) across 3 s idle/searching, 3 s pinned on the analog VTX
  and 3 s on an empty channel. The hardware raises no receive interrupt at all without a real digital
  frame, so the gate is the hardware frame detector, before any software threshold
  (`slot_pwr_thresh` / `br_pwr_thresh` in `ce_crt_param` only act after it). Beyond it sits the FCH
  decode (`fch_dec_isr`), whose CRC an analog carrier would also fail. No detector-threshold register is
  known; finding one would take a bit sweep using this counter as the metric.
- **Frame-detector sweep (`bbsweep` + `BBSWEEP_BRC=1`, `slope/detsweep/detsweep.log`), LO pinned at 5927:**
  `0x060`–`0x0fc`: no flip moved the frame-end counter. At `0x100` bit 0 (kills the gain loop, "KILL")
  the receiver changed state for good: from then on **`rx_br_end_isr` fires ~20×/s with no digital
  transmitter** (counter rising during every later trial, and after the sweep with nothing flipped), and
  the RX de-interleave DMA buffer `0x30170000` is **rewritten ~60–97 % per 300 ms**. The sweep died at
  `0x100` bit 17 (gain loop dead; it recovered by itself afterwards).
- **The new decoder output depends on the analog signal:** the 4096-byte-folded |int8| profile of the
  buffer versus the empty channel (5500 MHz): RMS difference 4.2 between two empty-channel captures,
  **15–21 with the LO at 5905–5929 around the 5917 analog VTX** (correlation 0.67–0.78 vs 0.93–0.95).
- **State left behind:** `0x0a0` = `1bc30200`, `0x0a4` = `80004373`: avlive's frame modification
  (frame start 0x200, RX slot stretched to 20.97 ms) was still applied (an earlier run's restore missed it).
  Working hypothesis: the stretched RX slot plus a baseband reset (`0x100` bit 0) makes the hardware close a
  broadcast window every frame (~1/42 ms) and run the decoder on whatever it received. Reproduce from a
  clean boot with exactly those two steps. Register dump: `slope/detsweep/bb_after.txt`.
- **Hazard: `0x30xxxxxx` is on-chip memory, not DDR.** A `/dev/mem` read of 2 MiB from `0x30100000` hung the
  whole SoC (SSH and RNDIS gone; power-cycle). Only the 128 KiB windows at `0x30140000`, `0x30170000` and
  `0x301b0000` are known safe; `memsnap` now refuses everything else. The power-cycle also ended the
  decoder-running state, so it has to be reproduced.
- **Reproduced after a power-cycle (`tools/analog/decon.c`):** on a clean boot the RTOS search fires
  `rx_br_end_isr` ~140×/s but the RX de-interleave buffer stays frozen. **Pinning the LO on the analog VTX
  alone** (`chainph 0xd8=0x8888c862`) makes the decoder write it (~97 % per 300 ms). avlive's frame change
  cuts the interrupts to ~25/s; the `0x100` pulse is not needed. The earlier "frozen counter" state was an
  RTOS that had stopped searching after hours of experiments.
- **Decoder output stream:** ring-like writes into `0x30170000` (beyond the 128 KiB we can read safely),
  bursts every ~8 ms of ~85 KiB, **~2.8 MB/s**. Values are full-range int8 soft values (2.5 % clipped).
  Folded per-position |x| profiles differ from the empty channel by RMS 5–8 (empty vs empty 1.5–3) at
  every LO from 5911 to 5923, so the content depends on the analog signal. The differences do not slide
  with the LO: consistent with de-interleaved (subcarrier-permuted) order, layout unknown.
  Rough coverage bound: ~1.4 M complex values/s against a 20 MS/s signal ≈ 7 % of the time, in slot-sized
  pieces, before knowing the layout.
- **De-interleave buffer layout (partial, 2026-12-10).** The RTOS logs `detintlv SRAM` / `DDR` per mode;
  `FUN_8a066250` puts dtintlv at `0x30170000` (mode 1) and HARQ at `0x30140000`. With the LO pinned on the
  analog VTX each decode writes exactly **144 KiB** from `0x30170000` (nothing past it; reads up to
  `0x301cffff` are safe, `memsnap` now allows that range).
  - 18432 little-endian u64 words, each holding **three 21-bit entries**: bits 0–6 and 7–13 are signed 7-bit
    values (uniform bit statistics, I/Q-like, ~10 % at the ±63 rail), bits 14–20 an unsigned 7-bit value
    skewed towards 0 (mean 6). Bit 63 is unused. Parser: `tools/analog/dtintlv_cells.py`.
  - 55 296 entries per decode = **36 × 1536**: reshaped that way the per-column mean of the third field is
    the same in every row (split-half corr 0.96; 32 × 1728 gives 0.35). 1536 = the data-carrier count of
    the 2048-FFT Avatar format, so rows are probably OFDM symbols and columns data cells.
  - Column order is **not** frequency order: the column profile repeats with period 192 (8 × 192) and
    stepping the LO 2–6 MHz does not shift it consistently under plain, stride-8 or 8×192 transposed orders.
  - The third field is uncorrelated with |I + jQ| (r = 0.003), so it is not a channel-gain scale.
  - **Open problem, possibly fatal:** if these are post-FFT, post-equalisation cells, the per-carrier channel
    phase (from the pilots) is not in the buffer, so the time-domain signal cannot be rebuilt even with the
    permutation solved; at best a per-symbol (~91 µs ≈ 1.4 lines) spectrum, i.e. a luminance histogram, not
    a line. Time coverage would be ~36 × 103 µs = 3.7 ms per ~8 ms decode.
- **Equaliser-bypass sweep (`tools/analog/eqsweep.c`, 2026-12-10, paused).** No register in the RTOS is named
  for equalisation; the RX block is programmed from the anonymous `bb_init_table_a/b`. The sweep flips each bit
  of `0x204..0x3fc` (address-like values skipped), averages 8 fresh decodes, logs |I|,|Q|, rail fraction and
  the 3rd field. Done `0x204..0x2c4` bit 5 (log on goggles `/tmp/eq_part1.log`, until power-off); resume at
  `0x2c4` bit 6. Decode-to-decode spread: |I| 12–17, C ~6. Stop-writing bits: `0x204`:14, `0x20c`:25,27–31,
  `0x210`:1,5, `0x230`:15 (all recover on restore). Only strong change: **`0x234` bit 0** (|I| 35, 47 % at the
  rail, C 58). Direct test (16 snapshots each, LO on VTX 5917 vs empty 5500): mean |z| on/off = 44/24 (VTX),
  35/48 (empty); no symbol-to-symbol or column-to-column phase coherence in any condition. Reads as a
  scaling/gain change, not shown to be a bypass; the AGC in front confounds level tests, and a phase test
  needs the carrier order first.
- **Carrier map from a fine LO sweep (`tools/analog/lomap.py`, data `work/rtos-exp/slope/lomap/`, 61 steps
  5905–5935 MHz at 0.5 MHz, 2 empty references).** Columns 192 apart respond identically to the LO (r 0.95–0.98,
  zero shift), so the 36 × 1536 view was wrong: a decode is **288 × 192 cells**, all rows on the same 192
  frequency positions. Within the 192, 179 positions fit one line of consecutive carriers at ~12.6 kHz spacing
  (≈ 2.4 MHz in all); the 13 misfits are at the high end with weak matches. Caveat: the alignment is ambiguous
  by ~2.38 MHz (≈ the span), so "one contiguous 2.4 MHz slice" is the simplest fit, not proven.
  Implication: in this state the decoder looks at only ~2.4 MHz of the analog FM signal (consistent with a
  narrow broadcast/search channel), not the whole band. Row-to-row power on the VTX channel changes slowly
  (lag-1 corr 0.8–0.9, empty 0.55) with a red spectrum and no line- or field-rate peak in 86 decodes.
  The 0x234 bit 0 phase test was not run on this map.
- **No image from the 2.4 MHz slice.** The cells have no phase structure: per-row |IFFT|² kurtosis is 1.98 for
  VTX and empty captures and for the same magnitudes with random phases or shuffled carrier order;
  adjacent-carrier coherence ≈ 0. Rendered as 288 rows × 192 carriers, decodes show three 96-row gain bands and
  a diagonal texture that is also on the empty channel; nothing follows the video.
- **Wider bandwidth via the stock `slave capture` command (RTOS CLI through `rtcmd`, freq in kHz):**
  `slave capture BAND FREQ_KHZ BW TRX PKG OFDM MAC0..3`, BW 0..5 (`slot_bw`; boot log: 4 = 20 MHz list,
  5 = 40 MHz list). Current values were band 1, bw 4, trx 6, pkg_len 4, ofdm 5, MAC ff ff ff ff.
  `slave capture 1 5917000 4 6 4 5 255 255 255 255` sets the LO to the same word we pinned (`0x8888c862`) but
  stops the broadcast search: the `rx_br_end_isr` counter freezes and the decoder never writes `0x30140000..
  0x301cffff` (12 snapshots). `slave capture end` does not restart the search (counter still frozen, buffer
  static even with the LO pinned); a power-cycle is needed. So the slot decoder only runs on a detected frame,
  and the 2.4 MHz slice we saw is the broadcast (BR) channel's search decode. Next lever: the BR bandwidth
  (`br_bw`, set in `FUN_8a064374`), not `slot_bw`.
- **Broadcast bandwidth (`br_bw`).** Config byte `br_bw` (= 2 in the boot log) is copied to the active slot struct
  `0x8a4d7fec` (+6, i.e. `0x8a4d7ff2`); `FUN_8a077e34` writes BB `0x188` bits 24–26 (0..4, live value 1). Setting
  0..4 while searching (data `work/rtos-exp/slope/brbw`, `brbw2`) keeps the decoder writing for every value, and
  the per-carrier profile at a fixed LO changes (corr with the default 0.07–0.14 vs 0.63 default self-split),
  so the field is live. The slice width could **not** be measured: `tools/analog/brbw_span.py` gives
  0.6 / 2.4 / 6.3 MHz for the same default value in three sweeps, so its widths are noise at this data volume.
  Combined with the absent phase structure, this route cannot yield an image; closed unless a phase-preserving
  tap turns up.
- **Peakiness sweep (`eqsweep` scoring K = <|z|^4>/<|z|^2>^2 across 192 carriers and R = adjacent-row |z| corr,
  both sign-flip invariant; LO 5923 MHz; baseline K 2.5–3.4, R ~0.3).** Done `0x100..0x134` bit 10; resumed.
  `0x100` bit 13 scored K 8.0 once but a direct 16-snapshot test gave K 3.4 (VTX, vs 2.9 clear) and no trace in
  the row × carrier image; on the empty channel it flattens the output (K 1.6, R 0.05): a normalisation/gain
  bit, not a bypass. Stop-decoding bits: `0x100`:0,19,27, `0x110`:19.
- **Peakiness sweep finished (2026-12-11): no equaliser bypass in BB `0x100..0x3fc`** (bbsweep's refused words
  and address-like values excluded; `0x204..0x2c4` had only the earlier level-scored pass). 3435 bits with
  ≥ 4 decodes: K median 3.5, p99 4.7. Rechecked with 11–16-snapshot captures:
  - `0x390` bit 10 (K 58.6): blanks the output on the VTX channel (99.7 % of cells exactly 0) but leaves 56 %
    nonzero on the empty channel: a signal-dependent gate/erasure, not a bypass (time kurtosis 1.2–2.0, no trace).
  - `0x2fc` bit 11 (K 6.9): K 3.4 on a full capture, normal.
  Stop-decoding bits: `0x150`:2,7,11,25,26, `0x2f8`:10, `0x304`:13, `0x39c`:24,25 (plus those listed above).
  **Conclusion:** no single BB bit exposes phase-preserving cells; the decoder-buffer route is closed.
- **Hazard: busybox `printf %x` of a value ≥ 0x80000000 gives a 64-bit `0xffffffff…` string.** Passed to
  `rtcmd "read_reg …"`, the RTOS read address `0xffffffff` and took a data abort (crash at 0x8a1ae9c0); frame
  search stopped and a power-cycle is needed. Compute such addresses on the host, never with busybox arithmetic.
  The RF driver ops table pointer `*(0x8a4b2d6c)` = `0x90a3cc6c` (RTOS heap, outside the identity window, so
  `devmem` cannot map it); RF calibration is `ops+0xc` (via `FUN_8a07e764`).
- **RF ops table read (2026-12-11, `rtcmd read_reg` with literal addresses, safe):** `0x90a3cc6c..` =
  8a41abb4 8a69056c 8a4b2cec **8a096158** 8a095e78 8a096030 8a095df4 8a096010 8a095d90 8a095ffc 8a095e3c
  8a0962c0 8a096024 8a095998 8a095f80 8a0960e4. These targets were never analysed by Ghidra (only reached
  indirectly). `ops+0xc` = `0x8a096158` is the RF bring-up/calibration sequence: it sets BB `0x190` bits 8–11,
  clears bits 16–31, sets `0x0c0` bit 24, pulses `0x000` bits 3 and 0, and waits on a completion poll. It then
  copies 10 result bytes from BB `0x5a0–0x5a8` (helper `0x8a09591c`) twice, once with `0x190` bit 31 clear and
  once with it set (two chains). Finally it restores `0x0c0`, sets `0x000` bits 8–10 = 5, and pulses RF register `0x2a` bit 0 over
  the RF SPI master at BB `0x1000` (`0x1008` enable, `0x1060` data FIFO, `0x1028` status; read helper
  `0x8a095eb4`). Live `0x5a0/4/8` = `0F9202FC C702E804 0000C80E`, static between reads. **No sample capture:**
  each calibration run yields 10 coefficient bytes and needs a BB reset pulse, so retriggering it in a loop
  cannot produce video-rate data. (Side find: the RF chip's SPI is driven from BB `0x60681000`, i.e. reachable
  from Linux, but shared with the RTOS.)
- **Refused-register sweep, part 1 (2026-12-11, `EQ_LIST`, 0x004–0x094 bit 6; log `eqL2.log`):** no bypass.
  0x004–0x06c: median K 3.8, max 4.8 (normal). From 0x070 on, the session sat in a lower-gain state (|I| ~12,
  K ~4.8 median, max 7.65 at 0x084 bit 21). This was drift after repeated revives, not a per-bit effect.
  **Decoder-killing bits** (decoder stops and stays stopped after the bit is restored; RTOS stays up, a
  `0x100` bit 0 pulse, later the full `decon` frame-change + pulse, revives it): 0x044 bit 1 is certain. Also
  logged were 0x044 bits 3/4/8/11/12, 0x060 bits 8–15, 0x074 bits 18/24–27, 0x07c bit 3, 0x08c bits 2/15/16 and
  0x094 bit 6. Some of these are false blames: revives did not always take, and the next bit was charged.
  After ~16 revives the state stopped recovering; the decoder now dies seconds after each `decon`, and a
  power-cycle is needed. Remaining: 0x094 bit 7 onward (0x098–0x0cc, 0x0fc, the 0x1xx/0x2xx/0x3xx refused
  registers, then 0x040, 0x104, 0x000, 0x1f8). Revives are now verified before resuming (`eqrun.sh`), and
  `eqsweep` no longer re-measures registers it skips entirely.
- **Refused-register sweep, part 2 (2026-12-11, fresh boot; logs `eqL3.log`, `eqL4.log`):** 0x094 bit 7 –
  0x0a0 bit 15 and 0x0a8 bits 0–12: no bypass (median K 4.2–4.4, max 4.95). 0x0a0 bit 14 and 0x0a8 bit 12
  stop the decoder. 0x0a0/0x0a4/0x0a8 are frame-slot timing words (paired 16-bit halves: 1bc3/1bc3,
  4373/4373, 0271/0271). After such a stop, `decon` restores frame-end interrupts (~55/2 s) but the decoder
  buffer at 0x30170000 stays static. Once, leaving the `decon` frame change in place (0x0a0 = 1bc30200,
  0x0a4 = 80004373) kept it writing for >1 min. Restoring the normal timing let it die again within seconds.
  After 0x0a8 bit 12 nothing revived it. Dead-state BB dump: scratchpad `bb_dead.txt`, to diff against a
  fresh-boot dump. (`memsnap` stdout carries an 8-byte header per snapshot; split at 4104, not 4096.)
- **Sweep stopped by decision (2026-12-11).** Covered: 0x100–0x3fc (non-refused, 3435 bits) plus refused/low
  0x004–0x0a0 bit 15 and 0x0a8 bits 0–12. No single-bit equalizer bypass anywhere. Not covered: 0x0a0 bits
  16–31, 0x0a4, 0x0a8 bits 13–31, 0x0ac–0x0cc, 0x0fc, the refused 0x1xx/0x2xx/0x3xx registers, 0x040, 0x104,
  0x000, 0x1f8: mostly control/timing words whose flips stop the decoder and can need a power-cycle each.

### Register update rates with the LO pinned (2026-12-11, `tools/analog/bbrate.c`)

Question: can a fast-updating estimator register (frequency offset, correlator) act as an FM demodulator?
`bbrate MS PIN` sweeps all of `0x000–0x7fc` (135 µs per pass) and then tight-polls a list (2–3 µs per poll),
with 0x0d8 pinned (VTX 0x7777b762 vs empty channel 0xaaaaaa5b). Run with the decoder in its dead
post-sweep state (frame search still running). `0x800–0xfff` mirrors `0x000–0x7ff`, as noted before.
- The `0x460–0x4f0` bank, all zero during plain search, is live here. Its words latch once per ~5.25 ms frame
  attempt (~20–44/s); `0x464` is a counter. These are per-attempt results.
- The fastest words besides AGC: `0x45c`, `0x51c`, `0x53c` (~840/s, the same on the empty channel),
  `0x540`/`0x458` (~400–500/s).
- **VTX-only:** `0x548` (signed 32-bit values, e.g. `fffe822a`, `0000c169`; ~400/s, ≥143 µs apart, in bursts)
  and `0x470` (low half counts up every ~6 µs inside a burst; upper half fixed, `f289`). Both read 0 on the
  empty channel, so they come from detection/correlation of the real signal.
- AGC `0x40c`: 31k changes/s (VTX) to 85k/s (empty), few distinct values, as before.
- **Verdict:** no register updates at video rate. The fastest signal-dependent value (`0x548`) arrives at most
  every ~143 µs, and only inside bursts. Analog video needs ≥ ~1 MHz; even one value per line needs 15.6 kHz.
  The FM-demodulator-via-estimator route is closed.

### AGC + decoder fusion: saved-data check (2026-12-11)

Idea: if the decoder rows are short-time magnitude spectra of the FM carrier, each row is a brightness
histogram of ~1 scan line, which could fix the AGC picture's tone curve. Check on saved 16-snapshot
captures (`slope/eqbit/off_5917|off_5500.bin`, `slope/b13/off_vtx|off_empty.bin`; 288 rows × 192 carriers,
`layout/cells.py` with `L=147456`):
- Raw row-to-row correlation is dominated by a fixed layout pattern (peaks at row lags 96/192, the same
  row index correlates across snapshots at +0.3–0.4) that is **identical on the empty channel**.
- With the fixed per-(row, carrier) pattern and per-row level removed, VTX rows vary more than empty ones
  (log-power residual sd 1.38–1.44 vs 1.13–1.14), but neighbouring rows are no more alike on VTX
  (lag 1: +0.10–0.15, lags 2–50: ~0) than on the empty channel. Consecutive lines of a static scene
  would be near-identical, so the rows are either not time-ordered lines or carry no brightness histogram.
- No change of scene exists in any saved capture, so the decisive test (camera covered vs bright light,
  watching whether energy moves between carriers) is still to run. Expectation: low.

### Address-like baseband words (2026-12-11)

Full BB dump (`0x000–0x3fc`, dead-decoder state) filtered for values in `0x30xxxxxx` / `0x8xxxxxxx`.
Real buffer pointers: `0x01c` = `0x82000000`, `0x308` = `0x30170000`, `0x340` = `0x30140000`, and two
not noted before, **`0x35c` = `0x82000000`, `0x364` = `0x82080000`**. All other hits are control words.
The boot tables (`bb_init_table_a/b`, `0x8a0915ec`/`0x8a0927d4`) write `0x308` = `0x83000000`,
`0x340` = `0x81000000`, `0x35c` = `0x82000000`, `0x364` = `0x82080000`. Runtime code moves
`0x308`/`0x340` to the `0x301x0000` SRAM buffers, but no code changes `0x35c`/`0x364` after boot.
`0x82000000` is not reserved memory in the Linux DT (only ICC `0x83840000`, cfg-dtb `0x83820000` and
the RTOS `0x8a000000` are). If the engine behind `0x35c`/`0x364` were active it would be writing into
Linux-owned RAM, so it is most likely idle or a boot default; it sits in the `0x340` (LDPC/HARQ) register group.
**[I]** post-demod HARQ buffers, not samples. Unverified on hardware.

### Sweep energy detector: window and trigger (2026-12-11, static)

Question: can the `0x528`/`0x52c` energy detector (one value per ~7.2 ms) be made to update near 1 µs?
- **[C] Window length = BB `0x0b4` bits 15:0.** `phy_sys_energy_detec_time_cfg` (`0x8a065c34`) writes `0x589f`
  (slot bw 4) or `0x8c61` (bw 5); in the other mode it calls `FUN_8a078d38`, which writes the **same value to
  `0x0b4[15:0]` and to the RX-slot length in `0x0a4[31:16]`** (per slot-CP case: `0x1640`, `0x2551`, `0x4373`,
  `0x7fb8`; bw 5 halves them). The boot tables write `0x0b4` = `0x0359xxxx` with the same low halves.
  Live: `0x0b4` = `0x03594373`, i.e. the window equals the whole RX slot.
- **[I] Units ~0.3 µs.** `0x4373` (17,267) ≈ a 5–6 ms RX slot of the 7.16 ms frame, consistent with
  `0x8000` ≈ 10.5 ms. So the detector integrates over the entire RX slot and latches once per frame,
  which is the ~139 Hz update. 1 µs ≈ 3 units.
- **Sweep setup (`phy_fs_start` helpers):** `0x180` bit 31 set and `0x184[7:0]` = `0x3c` (`FUN_8a078540`),
  `0x0c4` bit 10 (`FUN_8a078568`), `0x180[26:24]` = bandwidth and `0x224` bits 14/15 (`FUN_8a078484`),
  `0x224` bits 16–23 (`FUN_8a0784f0`). `freq_sweep_isr` reads `0x528` once per interrupt.
- **Open question (hardware):** does a short window give more updates (detector re-arms within the slot),
  or one short measurement per slot (still ~139 Hz)? The code only ever sets window = slot. Test: set
  `0x0b4[15:0]` to e.g. `0x0010` (~5 µs) with the LO pinned, measure the `0x528` change rate (`bbrate
  WATCH=0x528,0x52c`), restore. `0x0b4` was bit-swept only against the AGC period, never against `0x528`.
- **[C] Hardware test (2026-12-11, fresh boot, LO pinned at 5923 MHz, `bbrate WATCH=0x528,0x52c,0x0b4,0x560`,
  1 s each, log scratch `edtest.txt`):** `0x0b4` stock `0x03594373` → 139 changes/s, median interval 7,163 µs;
  window `0x0010` → 146/s, median 7,163 µs; window `0x0100` → 147/s, median 7,163 µs; restored → 139/s.
  `0x0b4` held its value throughout (the RTOS did not rewrite it). **The detector latches once per 7.16 ms
  frame whatever the window**: a short window gives one short measurement per frame, not more updates.
  The few extra changes (min interval ~1.6 ms) are not a new rate. Restored exactly. **Route closed.**
