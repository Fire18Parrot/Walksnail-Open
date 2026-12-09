# Review: mh1412/Artosyn-Reverse-Engineering (fpvOS developers)

Source: https://github.com/mh1412/Artosyn-Reverse-Engineering, head `cbc440a`
(cloned 2026-12-09 to the session scratchpad; not vendored here: the repo has
no top-level license, so its code and text are not copied into this project).

**Weighting:** this is work by experienced fpvOS developers. Where it and our
notes disagree, treat theirs as the stronger evidence and re-check ours.

## What is relevant to the Walksnail goggles

Their AR9201 study is on the **Avatar Moonlight VTX (39.44.18)**: same
SoC family as our V1 goggles, Linux 4.9.38, A7 FreeRTOS started by
`boot_assist`, RTOS linked at `0x8a000000`, external `rf8003` transceiver.
Pages: `docs/soc/ar9201.md`, `docs/protocols/ar9201-radio-protocol.md`,
`docs/protocols/moonlight-radio.md`, `docs/experiments/moonlight-sdr-decoding.md`,
`tools/moonlight/`.

### Cross-check against our live goggle data (session-20261207 watch dump)

| Register | Moonlight VTX (theirs) | V1 goggles (ours) | Reading |
|---|---|---|---|
| `0x60680234` RX CP `[15:14]` | `0x9551460c`, field 1 | `0x9551460c` | identical word; 1/8 CP |
| `0x60680004` TX CP `[7:6]` (user 0) | `0x4000c05c`, field 1 | `0x4000c044`, field 1 | same CP selector; low bits differ (role?) |
| `0x60680004[20:18]`, `0x60680020[31:30]` force-rep2 | 0 | 0 / `0x0800b030` → 0 | same stock state |
| AR9201 `0x240–0x2ff` vs AR8030 `0xc10–0xccf` | 30/48 words match | 30/48 (ar8030-kinship.md) | independent agreement; "related block, not field spec" |

The RTOS functions they trace exist in our goggle RTOS at different addresses
(different build): `phy_repeat_mode_config` ours `0x8a066d7c` (theirs
`0x8a05e378`), `phy_slot_tx_set_bw` `0x8a078720`, `phy_mcs_cfg` `0x8a05c1e8`,
`mac_tx_stream_video_send` `0x8a06e36c`, `MODE_BROADCAST` `0x8a0717c4`,
`goden_config` `0x8a0903f8`, `ar_bb_goden_mode_open` ~`0x8a08db58`,
`rf8003_init` ~`0x8a07df54`. Their register-field map should therefore
transfer to our goggles, but each field still needs a goggle readback before use.

### Measured Avatar PHY (Moonlight, 20 MHz, ch 5735 MHz)

22.4 MS/s, 2048-FFT, 10.9375 kHz spacing, CP 256 (1/8), 1728 occupied carriers
(1536 data + 192 pilot), training = sequence A only, 2 BPSK header symbols
(4 × 384 coded bits), 48 payload symbols, 2 spatial streams (Alamouti
relation), 64-QAM, WiMAX-style 2304-bit rate-1/2 QC-LDPC, 288-byte records with
an 8-byte header ending `0x5a`, HEVC payload. Wide video interval ~5.3 ms, a
narrow 5 MHz broadcast burst ~1.46 ms before it. Unresolved there: FCH coding,
hopping, pairing.

## What this changes for us

1. **Raw I/Q from the goggles: verdict unchanged.** They found no on-chip I/Q
   stream either. Their AR8030 receiver indicators (`BB+0xe35/0x4ec/0xf4c`) are
   level/gain/offset observations, like our `0x60680528` energy word. Their
   I/Q came from an external B210 (two coherent RX at 22.4 MS/s, 40 ms capture).
2. **New positive path: external SDR decode of Avatar video works** (960/960
   LDPC words, 76,501 HEVC bytes). It needs a coherent 2-RX SDR; single RX did
   not recover all decisions. Not yet shown for the V1 goggles' VTX or for
   other bandwidths/MCS.
3. **Patched RTOS loaded to RAM is proven on AR9201.** They ran one-boot
   RAM-loaded RTOS changes and saw them on air (TX CP 1/8 → 1/16, stride
   2304 → 2176). This validates our `boot_assist` route (byte-sum only, no
   signature, see baseband-rtos.md) as the way to do PHY experiments without
   flashing. A link-level change (e.g. shorter CP / lower latency) needs both
   ends patched.
4. **AR8030 cannot directly receive AR9201** (A vs A×B training, 4×384 vs 8×192
   header). Only a host-translated payload decoded on AR8030 hardware.

## Reproduction (2026-12-09)

Their decoder (`tools/moonlight/decode.py`) was audited first (no network,
no subprocess, `allow_pickle=False`), then run in an isolated venv on their
bundled sample (sample sha256 `89e2cdd9…45d2` verified). The output matched
their claims exactly: 5 bursts, 960/960 LDPC words (iterations 0/1/2 =
140/804/16), records 156–175 with no gaps, 76,501 HEVC bytes, sha256
`7216e54309328711804c0f3abeccfd07aaf28e29ab21d6ed8137d4c6c767e11a`.

## Follow-up: setters located in our goggle RTOS (2026-12-09)

The same leaf functions exist in our image, shifted +0x8ec8 from their build:
TX CP `0x8a079df4`, RX CP `0x8a079e14`, force-rep2 `0x8a079e30` (mode 1 sets
`0x4[19:18]=1`, clears bit 20, sets `0x20[31:30]=3`). A first RAM-load
experiment image is in `work/rtos-exp/`; procedure is runbook section F.
