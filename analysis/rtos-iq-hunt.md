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
