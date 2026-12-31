# Analog / raw-I/Q research log — 2026-12-19 (goggles V1, UART + USB)

> **Working log, kept for the evidence.** For the conclusions read
> [`analog-iq-research.md`](analog-iq-research.md).

Working log behind `analog-iq-research.md` (the summary). Paths like `goggles/…`, `tools/…`, `logs/…` and `patches/…` refer to the session workspace; the code is in `research/iq-2026-12-19/` (`goggles/src`, `goggles/scripts`, `host`, `patches`). Raw logs are not in git.

## 1. USB (RNDIS) outage — fixed (hardware)

- Goggles side was healthy throughout: gadget `g1` (rndis+hid, 1d6b:0104) bound to
  `60500000.dwc3`, `DCTL` run/stop = 1, `GCTL` PRTCAPDIR = device, D+ pull-up on, link idle (U3).
- PC side: `usb 1-6 ... full-speed ... device not accepting address, error -71` at boot, then nothing,
  even across a full power cycle. That is the signature of a broken/shorted D− (D+ pull-up detected,
  no differential data).
- The USB-C experiment (`/record/usbc-data.sh`, `usbc-host.sh`, `usbc_on.ko`/`usbc_retry.ko`) was RAM-only;
  firmware (`/lib/firmware/tcpc.bin`, `dp.bin`) and the DT USB nodes are stock.
- Root cause: damaged internal micro-USB trace. ParrotFPV rebuilt it; after that the goggles enumerate at
  high speed (`Artosyn Sirius`, rndis_host). PC side: NetworkManager connection `goggles-rndis`,
  192.168.3.1/24; goggles 192.168.3.100 ping OK, SSH :22 and web UI :8080 open.

## 2. New leads from Discord (#project-sdr-analog) and the repos they point to

### martin-calvin/doraemon (AR9201 camera-board SDK, no radio)
- `usr_app/dtb/artosyn-cfg-smart-usb-data.dts`, `clock_gate` node: power-down bits for the radio
  analog front-end **inside the AR9201** — `SAR10_1_2_state 0x60680380[0:1]`, `QDAC_IDAC 0x60680384[21:22]`,
  `QDAC_IDAC2 0x60680388[13:14]`, `adc_dac 0x6068038c[0..5,30,31]`, `ADCI_ADCQ 0x60680390[22:23]`,
  `ADCI_ADCQ2 0x60680394[14:15]`, `ADCI_ADCQ3 0x60680398[6:7]`. Confirms the AR8003S hands analog I/Q to
  on-SoC ADCs (three I/Q pairs).
  - On the goggles all of `0x60680380..0x6068039c` read `0` (front-end powered) [C, read-only].
  - These sit in baseband page 3, which `sdk_tapsw` already bit-flip-swept (`0x304–0x3fc`) with no
    sample-rate word appearing. They are gates, not a data port.
- `usr_app/pin_share_dump/main.c`: full 140-pad function table. Pad config word =
  `0x60633000 + (pad/3)*4`, 3-bit function at bit `(pad%3)*10`. Mux selectors at `0x60633110/0x114`.
  - Table verified against the goggles: pads 120–132 read as `BB_SPI_A`, `BB_RXTX_A`, `BB_ENABLE_A`,
    `BB_RXHP_A`, `BB_RX_LNA_VBIAS_2G`, `BB_PA_ON_2G`, `BB_ANT_SW_SEL(_N)`; pads 36–38 `BB_SPI_B` [C].
  - **`MON_OUT_0..31`** — a 32-bit monitor/debug output bus, muxable onto the camera DVP and I2S pads:
    MON0–3 pads 83–86 (GPIO_A2_2..5), MON4–11 pads 87–94 (GPIO_A3_0..7), MON12–13 pads 95–96
    (GPIO_A2_6..7), MON14–15 pads 97–98 (GPIO_B0_0..1), MON16–23 pads 99–106 (GPIO_B3_0..7, MON16 is the
    pad's *default* function), MON24–31 pads 67–74 (GPIO_C2_0..7).
  - Also `BB_DEBUG_{MOSI,MISO,SCK,CSN}` on pads 25–28, `TRACE_DATA_0..7/TRACE_CLK` on PWM pads.
- GPIO mapping [C]: `GPIO_<port><ctrl>_<bit>` → controller `0x40400000 + ctrl*0x20000` (snps,dw-apb-gpio),
  port A..D → `ext_port` `0x50/0x54/0x58/0x5c`. Checked: `typec-gpios` = gpio-39 = GPIO_A1_7 = pad 28.
- Read-only poll: `0x40460054` (GPIO_B3, incl. pad 99 = MON_OUT_16) static `0x0`; no other MON-port
  register changes. Either no monitor source is selected or the input buffer doesn't see the pad.

### ririyeye/update_92, ririyeye/artosyntool (P301 / AR8003S builds)
- Same BB map (`0x60680000 + page*0x100`), LO word decode (`0xd0..0xf8`: int = `x&0xff`,
  frac = 24-bit byte-swapped, 5G step 60 MHz), `rtcmd debug_mode`.
- `ar_dbg_client`: client for an on-device `ar_reg_trace` server (TCP 12345) that samples BB registers on
  BB IRQs (`RX_BR_END`, `SLOT_SOP`, `RX_RDOUT`, `FREQ_SWEEP`, …). Per-IRQ rate — slower than `avlive`
  polling, not an I/Q tap. Gives register names (page4 `0x08/0x0C` = USER0_GAIN, page5 `0xFC[23]` = FCH state).
- No sample-capture path in either.

## 3. Where raw I/Q stands

- Repo conclusion (2026-12-11, hardware) still holds: no CPU-visible ADC sample register in the BB block,
  even under a patched RTOS.
- New, untested route: **route the ADC stream to `MON_OUT` and read it back** — either internally through
  the GPIO `ext_port` registers (if the pad input buffer tracks an alt-function output) or externally with a
  logic analyser on the DVP/I2S pads. Needs the MON_OUT source-select register, unknown so far.
  Candidates next to the pad mux: `0x60633100`=`0x1`, `0x60633104`=`0x90000000`, `0x60633108`=`0xC0`,
  `0x6063310c`=`0x1`.
- Fallback route documented in repo: RTL8812CU/8822CU dongle as SDR (wifi-sdr/devourer) on the internal
  micro-USB — loses the RNDIS link while plugged in.

## 4. MON_OUT experiment — run, negative for internal readback [C]

Helper: `goggles/mon.sh` (uploaded to `/tmp/mon.sh`; `save`, `restore`, `setfunc <pad> <func>`, `poll <addr> <n>`).

- Muxed pads 100–106 to `MON_OUT_17..23` (pad 99 already `MON_OUT_16`); `GPIO_B3` ext_port `0x40460054`
  stayed `0x0`, DDR input.
- Single-bit sweep of `0x60633100`, `0x60633104` (all 32 bits), `0x60633108`, `0x6063310c`, 20 reads per bit:
  no bit made MON16–23 non-zero. (Busybox `$(( ))` is signed 32-bit: format writes with `printf 0x%x`, or
  values with bit 31 set are rejected by `devmem`.)
- **Decisive control:** console TX pad 41 (`SEC_UART_SOUT`, func 2 = `UART_SOUT0`, GPIO alias `GPIO_C1_1`,
  ext_port `0x40420058` bit 1) read constant `0x000000C0` (bit 1 = 0) during 3000 lines of console output,
  although an idle UART TX is high. Setting each of the pad field's other bits (23–29 of word `0x60633034`)
  changed nothing; the console kept working.
  → The GPIO input path does not see a pad while it is in an alternate function. MON_OUT cannot be read
  inside the chip; it only reaches the balls (external logic analyser — out of this session's scope).
- All registers restored (`0x60633084/88/8c`, `0x60633034`, `0x60633100..10c` back to the saved values).
- SAR ADC lead also closed: repo already shows `0x60600014/1c` is a free-running counter, and the firmware's
  only SAR use is channel 3 (power/thermal).

## 5. Previously proposed experiment (kept for reference)

1. Mux 4–8 unused MON pads (pads 88–94, currently PDATA1_x camera inputs, no camera on goggles) to their
   MON_OUT function. RAM-only, undone by power-cycle.
2. With a VTX on R8 (5917 MHz) and the LO pinned (`iqrecv`'s method), step the candidate select words
   `0x60633100..0x6063310c` one field at a time, restoring after each, and poll the matching GPIO `ext_port`
   for a word that changes on every read.
3. Abort/power-cycle rules from `analysis/rtos-iq-hunt.md` apply; avoid `0x60636000+` (hang list).

## 6. Pin map zip and Discord repos, second pass (2026-12-19)

- The pin map's `main.c` is byte-identical to doraemon `pin_share_dump/main.c`. `pads.csv` is generated from it plus the three doraemon board DTS files (`index.py`).
- The only radio pins it adds beyond MON_OUT are a **baseband debug SPI** on pads 26–29 (`BB_DEBUG_MOSI/MISO/SCK/CSN`, func 0), plus the RF8003 control SPI (`BB_SPI_*_A/B`) and the PA/antenna/RXTX strobes.
  - On the goggles, all four debug-SPI pads are muxed to GPIO (func 1): `0x60633020=0x0691A069`, `0x60633024=0x0691A409`.
  - It is an external port, so it is out of scope for the internal-only session. It is a candidate for a later external session.
- doraemon: `ar_dbg_service` only forwards baseband tool messages to the RTOS (the `ar_bb_rpc_l2r_msg` passthrough). `rtcmd` writes a line to `/dev/remote_cmd`, the RTOS shell. Both binaries are on the goggles in `/local/usr/bin`.
  - The RTOS shell commands are documented in `analysis/baseband-cli.md`.
  - None of them dumps raw samples: `bb_dump` dumps the decoded stream, and `sram_dump` has no consumer.
- artosyntool: `ar_dbg_client`/logcat samples baseband registers through an on-device `ar_reg_trace` (TCP 12345), which is not running on the goggles. It is a register tracer, not an I/Q tap.
- Neither of the other two repos linked in Discord (`test_code_artosyn`, `image-amazing/Artosyn`) has radio code.

## 7. Deeper sweep, round 2 (2026-12-19, afternoon)

Vendor images stayed in the scratchpad only (none in git). Tools added: `tools/tftprx.py` (a TFTP upload receiver, because the goggles have no `nc`) and `tools/uartrun.py` (long UART runs logged to `logs/`). `goggles/wo hunt` takes an optional start bit.

- **Sky (VTX) firmware 39.44.18, DSP check: no DSP firmware.**
  - The OTRA image has no `ceva` partition.
  - `/factory/ceva/` holds only CNN weights and configs (MobileNet-SSD, MTCNN) for camera face/object detection (`librsface.so`).
  - `shell/run.sh` has `ar_dsp_bootup 0 /local/usr/bin/ceva0_scalar.bin` commented out, and that binary is not in the image.
  - The CEVA cores sit in the camera cluster, with no path from the radio ADCs (repo, `rtos-iq-hunt.md`).
  - Closed on both units.
- **Goggles RTOS baseband init tables, decoded.** The RTOS was pulled from `/dev/mtdblock19` over TFTP.
  - `bb_init_table_a` (`0x8a0915ec`) is `###DJI_MODE###`, the normal link mode.
  - `bb_init_table_b` (`0x8a0927d4`) is `###MULTI_USER_MODE###`. Both are chosen at `0x8a08db0c`.
  - Page 3 in table A: `0x308=0x83000000`, `0x340=0x81000000`, `0x35c=0x82000000`, `0x364=0x82080000`, `0x370=0x8000`, `0x374`–`0x3fc=0`.
  - Page 3 in table B: `0x308=0x8a9e8b38` and `0x340=0x8a844b38` (RTOS RAM). It also sets `0x370=0x6000/0`, `0x374=0xff`, `0x37c=0x5000000`, `0x39c=1`, `0x3a0=0x35765317/0x35763376`, `0x3a4=0x80`, `0x3c0=0x46633`, `0x3d0=0xa700`.
  - Table B is a second-user decoder configuration, not a sample path.
- **DMA tripwire hunts.** The unused bases `0x35c`/`0x364` were pointed at the top of the ION heap (`0x9ff00000`, pre-filled with `0xffffffff`). Every bit was flipped one at a time, with a 20 ms dwell each, then restored.
  - Page-3 words tested: `0x304`–`0x3fc` (all words not listed below), `0x370` bits 1–31, `0x380`–`0x388`, `0x38c`–`0x394`, `0x3b0`–`0x3fc`.
  - Result: **no writes, ever.**
  - Table B's tail values applied together (`0x39c`, `0x3a0`, `0x3a4`, `0x3c0`, `0x3d0`): no writes, and the gain loop was unchanged. Restored.
- **`0x370` bit 0 freezes the SoC instantly** (four times this session), even with every zero base in the `0x35c` group pointed at safe RAM.
  - So it is not a DMA start into address 0. Most likely it is a baseband clock gate or reset.
  - Never set it. Bits 1–31 are harmless.
- **Monitor-bus capture: none.** The only RTOS writers of `0x60633110` (`0x8a00def8`, `0x8a0b2cac`) select pin functions for peripherals.
- **`BB_DEBUG` (pads 26–29) and `SPI_DBG` (pads 22–25) are debug slave ports** (MOSI is an input to the chip): an external host's register access, not a data stream.
- Status of the remaining internal routes: all closed, here or in the repo (`rtos-iq-hunt.md`, `rf-signal-chain.md`).
  - Already closed in the repo: the gain-loop rate, the energy-detector window, estimator registers, RF-chip status registers, calibration (10 coefficient bytes per run), PLLs, the gated block and the DSP.
  - Raw I/Q on V1 needs external capture: MON_OUT on the camera/I2S pads, or the debug ports as a register-access aid. In software, the gain-loop picture (`avlive`, ~100 kHz luma) is the ceiling.

## 8. Can an on-chip peripheral read the MON_OUT pins? Definitive no (2026-12-19, evening)

Setup: jumper between the board's `UART_TX5` and `UART_RX5` pins (pads 136 → 135; free connector, user-approved). UART5 is `ttyS3` at `0x40550000`. Script: `goggles/loop5.sh`.

- **Loopback baseline:** with pad 135 in func 2 (`UART_SIN5`, input selector `0x60633110[3:2]=2`), UART5 received its own `LOOPBACK-0123456789` byte for byte.
- **Gating:** with pad 135 switched to func 0 (`GBE_INT`), func 1 (`GPIO_A4_0`) or func 3 (`I2C_SCLK3`), UART5 received **0 bytes**, while the jumper still drove the pin. After restoring func 2, the loopback worked again.
  - So a peripheral's input from a pad exists only while the pad is assigned to that peripheral's function. The `0x60633110`/`0x114` input selectors only choose *which* pad, among those assigned to the function.
- **GPIO mapping confirmed:** `GPIO_<port><ctrl>_<bit>` is controller `0x40400000 + ctrl·0x20000`, port ext register `0x50 + port·4`. A UART5 break (LCR bit 6) dropped `0x40480050` bit 0 (`GPIO_A4_0`, pad 135 in func 1) from 1 to 0 and back.
  - This morning's mapping was therefore right. The negative MON_OUT readback in section 4 stands: GPIO also reads a pad only in GPIO function.
- Consequence: MON_OUT pads driven by the monitor bus cannot be sampled by GPIO, UART, I2C, I2S or the DVP camera input, because each needs the pad in its own function.
  - None of the user-approved pins (UART5 pads 135/136, I2C2 pads 34/35) has a MON_OUT function, so a jumper cannot bring the bus to a readable pad either.
  - MON_OUT exists only on pads 68–75 and 84–106.
- Side results:
  - UART7 (`0x40570000`, Linux-disabled) works in internal loopback.
  - Pad 86's default function is `DVP_EXT_OUT_6` (camera-port output).
  - The pad 86 tests (UART7 selector to pad 86, then funcs 0/1/3/4/6) received nothing.
- All pad words, selectors and GPIO registers were restored (`0x606330b4=0x0491282A`, `0x60633110=0x100F0009`, `0x60633070=0x04611846`). `ttyS3` is left at 115200 raw.

## 9. The gain loop CAN be sped up: baseband clock divider `0x606320b8` (2026-12-19)

The repo concluded the ~5.3 µs AGC period was fixed silicon. It isn't. The radio baseband runs from a clock divided by the byte at **`0x606320b8`** (stock `0xC8` = 200). It sits in the analog/clock block at `0x60632000`, which the SPL programs (the routine at `0x300122bc` writes `0x20a8`/`0x2040`/`0x2038`).

How it was found: `goggles/pllhunt.sh` nudged each non-zero byte of `0x60632000`–`0x60632170` and timed the radio frame with the new `wo fper 0x60680528 MS` (median and mean interval of the energy word, ~0.1 µs precision; stock 7,163.05 µs).
- Only `0x20b8` moved it: 208 → 7,449.6 µs, 192 → 6,876.5 µs, i.e. **period ∝ value**.
- Positive control: `bb_state` `0x60630008[1:0]`. 2 = stock, 3 = exactly half speed (14,326 µs frames, 10.5 µs gain loop), 0 = clock off (frames stop), 1 = loop dead (slow source).

Divider sweep (`goggles/bbclk.sh`, `GAP=500` for the gain meter `wo gper N GAPNS`). The SoC stayed up and restored exactly each time:

| `0x606320b8` | speed | frame (µs) | gain-loop update (µs) |
|---|---|---|---|
| 200 (stock) | 1.00× | 7,163.1 | 5.2 |
| 160 | 1.25× | 5,721.9 | 4.16 |
| 100 | 2.00× | 3,581.5 | 2.6 |
| 70 | 2.86× | 2,507.1 | 1.88 |
| 60 | 3.33× | 2,148.9 | 1.54 |
| 50 | 4.00× | 1,790.8 | 1.28 |
| 40 | 5.00× | 1,432.6 | 1.03 |

- The frame engine and the gain loop both track the divider exactly down to 40. Lower was not tried.
- Not yet known:
  - Whether the gain values stay meaningful at speed (with no signal the low byte of `0x410` only toggles 41/64 at every setting, including stock).
  - Whether the ADC sample rate and the channel filter scale too.
  - Whether the RF LO stays put.
- Next: run `avlive` on the VTX (5917 MHz) at dividers 200 / 100 / 70 / 50 and compare pictures. This needs an ARM-musl build of `avlive` (no cross toolchain on this PC).
- Restore value: `devmem 0x606320b8 32 0xc8`. A power cycle also restores it (RAM-only register).

### 9b. Picture test at the faster clock: no improvement yet (2026-12-19)

Tooling:
- `avlive` is rebuilt with Zig 0.17.1 (`zig cc -target arm-linux-musleabihf`, in a scratchpad venv) from `goggles/src/avlive.c`.
  - Patches: `-DW=` sets the grid width (48 or 96 cells). `AVLIVE_GRP_US` sets the update-grouping window.
  - Binaries are in `goggles/bin/`.
- `goggles/avcmp.sh` and `goggles/avtune.sh` (specs `div:bin:grp:pin:tag`) run avlive per divider with the stream on and restore the divider.
- `tools/avframes.py` scores a stream: frame-to-frame noise, horizontal gradient (detail) and contrast.
- `wo gcap PIN N FILE` records raw gain events with the LO pinned. `goggles/losweep.sh` sweeps LO offsets.
- `tools/linesnr_gc.py` and `tools/linefold_gc.py` measure line-rate content in those captures.

Results, with the VTX on R8 and every run 8 s:

| divider | pin (LO) | tracker | noise | detail | contrast |
|---|---|---|---|---|---|
| 200 (stock, baseline ×2) | 0x8888c862 / 0x8988c862 / 0x3333f362 | locked, ±0.01 line | 3.1–5.2 | 11.2–11.6 | 56–58 |
| 160 (1.25×) | +10 and +12.5 MHz | lost, ±0.4 line | 32–34 | 1.1–1.6 | 4 |
| 133 (1.5×) | +12.5 and +15 MHz | lost | 27–33 | 1.2–2.0 | 3 |
| 100 (2×) | +20 MHz | marginal | 9.6 | 8.3 | 41 (a periodic pattern, not the scene) |
| 100 (2×) | +10 / +30 MHz | lost | 33–36 | 1.1–1.4 | 9–13 |
| 70 / 50 | various | lost | 18–29 | 1.0–1.7 | 5–15 |

Raw gain captures:
- With the loop sped up, line-synchronous structure stays about as weak as stock at 2× (fold z ≤4.5).
- At 2.86× it disappears (z ≈ 0.3 at every offset).

Conclusion so far: the clock divider makes the gain loop update faster, but the video information in the gain stream does not follow. Even 1.25× loses the picture.

So something else scales with this clock and breaks slope detection. Candidates:
- The ADC rate and channel-filter edge move, so the slope operating point moves.
- The detector window shortens.
- The RF reference shifts.
- avlive's fixed constants (HOLD_US 12, loop alpha 0.55) no longer match.

Next: find what this clock does to the RX filter and detector, e.g. the gain response to a CW tone stepped across the channel at stock vs 1.25×. That needs a signal source with a known frequency; the VTX on a dummy load barely moves the mean gain (146 at every offset).

### 9c. Why the faster clock breaks the picture: the gain loop outruns its samples (2026-12-19)

Controls, all at stock clock:
- VTX off: the gain barely moves (29 changes in 0.5 s, against ~100,000 normally). avlive cannot lock (phase error 0.3–0.4 line). **The stock picture is the camera.**
- VTX on, LO pinned on 5500 MHz (417 MHz from the VTX): **the same picture**, same scores. The VTX on the bench reaches the gain loop whatever the tuning. The picture is the VTX's envelope (incidental AM and/or front-end response), not slope detection on the channel filter edge as `docs/analog.md` says.

Raw gain stream (`wo gcap`, time base from the CPU clock, which a goggles `usleep 3` vs PC clock shows stays real-time at divider 100):
- Stock: the strongest periodic component is ~15.6–15.7 kHz, the NTSC line rate (the gcap time axis is about ±1%). Line-to-line correlation is 0.85, half-line −0.07 to −0.3.
- Divider 100: the same component sits at **31.2 kHz** (+62, +93 k harmonics), with half-line correlation +0.90.
- Divider 70: **43.7 kHz** (2.80×; 200/70 = 2.86×).
- The camera's line rate cannot change, so the gain logic is time-compressing the signal by the clock ratio. Most consistent explanation:
  - The ADC sample clock does **not** scale with `0x606320b8`.
  - The faster gain loop runs through the sample stream faster than it is written, re-reading and wrapping.
  - That fits the doubled-copies picture at 2×.
- So the divider gives faster register updates with **no new information**.

A real speed-up would need the sample clock raised together with the BB divider. The sample clock most likely comes from the RF chips or a bandwidth mode. Test metric: with the divider at 100, the line component must return to 15.73 kHz.

### 9d. 40 MHz mode + faster divider: no picture (2026-12-19)

The idea: the 40 MHz mode should double the sample rate and the divider doubles the loop, so together they would give real 2× samples.
- `goggles/bw40.sh`: `rtcmd slave capture 1 5927 5 6 4 5 0 0 0 0` (repo's full 40 MHz switch). Then, at dividers 200 and 100: `wo gper`, `wo gcap`, avlive. Log `logs/bw40.log`, data `logs/bw40/`.
- The switch took: `0x150` 0x3406a8c4 → 0xb506a8c4, `0x0a4` 0x43734373 → 0x22f222f2.
- 40 MHz at divider 200:
  - Gain loop median 5.78 µs.
  - The gain drops to 42±30 (stock 146±11) and swings slowly.
  - Line correlation after a 3 kHz high-pass is +0.22 (stock +0.87).
  - avlive is not locked: noise 36, detail 4.1.
- 40 MHz at divider 100: loop 2.7–2.95 µs, gain 62±40, line correlation +0.26, half-line +0.59. avlive: noise 21, detail 5.8, no scene.
- So the 40 MHz mode itself, at least as `slave capture` sets it up, destroys the envelope signal even at stock clock. The combination shows nothing usable.
- The goggles stay in 40 MHz mode until power-cycled.

Interrupted `wo gcap` leaves BB `0x0d8` pinned. Harmless, and a power cycle clears it, but gcap should restore it on a signal (todo).

**Where this leaves analog:**
- Stock avlive (greyscale, ~12 samples per line) is the working path.
- Every software route to more samples per line now has a measured reason for failing:
  - Divider: re-reads samples.
  - 40 MHz mode: kills the envelope signal.
  - Earlier work: registers, PLLs, RF chip, sample taps.

## 10. avlive was running untuned: fix = baseband restart before start (2026-12-19)

**Correction to 9c.** "The picture is the VTX envelope regardless of tuning" is only true in a degraded radio state.

Frequency-estimator hunt (no luck):
- `wo msnap PIN K FILE [LO HI]` snapshots all BB words with the LO pinned. `goggles/cfohunt.sh` covers 9 offsets around 5917 plus 5500. Data `logs/cfohunt`, ranking `tools/cfoscore.py`.
- Only the gain words change fast. `0x558`/`0x55c` hold offset-dependent signed values, but they update about once per 67 ms (per detection event). There is no continuous CFO/discriminator register.
- Wide LO sweep, 5100–6400 MHz with `wo gcap` (`goggles/lowide.sh`, `tools/vidsnr_gc.py`): flat video SNR +4…+8 dB and flat gain ~152. The radio was not tuning at all.

The state problem:
- Right after boot (cfohunt), the pin tunes: the four-chain gain is ~113–131 within ±8 MHz of the VTX and ~165 outside.
- Later (after avlive sessions / time), it stops: gain ~152 everywhere. This holds whether the pin is written lazily (`wo gcapl`), with idle spins between reads, or with any read range (`msnap` LO/HI). So it is not bus hammering and not a read side effect.
- After `rtcmd stop_bb; sleep 1; rtcmd start_bb`, tuning is back: 118–128 in band vs 175 far (`logs/rst`).
- After the restart every avlive frame variant tunes (`AVLIVE_A0LO`/`AVLIVE_A4HI` env added to `goggles/src/avlive.c`; `logs/frav`):

  | frame variant | 5928 | 5500 |
  |---|---|---|
  | both (stock avlive) | noise 3.6, contrast 55 | no picture (noise 28) |
  | receive slot only | noise 5.5 | no picture |
  | broadcast slot only | noise 4.7 | no picture |

  Without the restart, 5500 gives the same picture as 5928: the leakage/untuned state.
- Tuned sweep with a restart before each run (`logs/tsweep`, `logs/rep`):
  - Upper edge: 5928 has the most detail (12.1 avg, noise 5.6). 5929 has the lowest noise (3.5) but less detail (9.8).
  - Lower edge: 5907 with SIGN +1 (inverted slope) gives noise 5.8, detail 11.3.
  - 5926 and 5930 fall off the edge.
- On the bench, tuned quality ≈ the old leakage picture (the VTX is ~1 m away). At range only tuned reception will work, so this is the real operating mode.

Fix: `patches/analog-start.sh` (diff `patches/analog-start.diff`).
- Restarts the baseband before exec'ing avlive. Opt out with `ANALOG_NO_BBRESTART=1`.
- Default pin is 5928.0 (`0xcdcccc62`). Not applied to the repo or the goggles yet.
- Note: `/record/analog/args.txt` on the goggles overrides the pin.

The user cancelled any supersampler / frame-stacking route permanently (2026-12-19).

## 11. Analog launcher fix installed; raw-I/Q test-mode hunt, round 3 (2026-12-19)

**Installed:** `/local/plugins/analog/start.sh` = `patches/analog-start.sh`.
- Restarts the baseband before avlive; default pin 5928.0.
- The original is backed up as `/record/analog/start.sh.bak-20261219` (md5 7d6d8d41…). New md5 3bc88613….
- `/record/analog/args.txt` (`0x58f2cb62 -1`, 5927.8) still overrides the pin.
- Verified: run by hand, locked within 0.03 line, SIGTERM stops it cleanly.

**Test-mode leads checked (the user's hypothesis: raw I/Q sits behind an undocumented test mode):**
- RTOS CLI (46 commands, `analysis/baseband-cli.md`):
  - `sram_dump` only toggles byte `0x8a4ac2e6`, and nothing else in the RTOS reads it (no `movw #0xc258`+`#142` or direct reference besides the handler).
  - `rf_cali` (`0x8a04f690` → `0x8a07dd20`) is not a calibration. It sets pads 121–128, 130 and 132 to function 2 and then their drive strength ("config ds %u").
  - Those pads in function 2 are the BB→RF control lines: `BB_SPI_*_A`, `BB_RXTX_A`, `BB_ENABLE_A`, `BB_RXHP_A`, LNA bias, `PA_ON`, antenna switch. Not a sample bus.
- Together with the DT clock gates (three ADC pairs `ADCI_ADCQ`…`ADCQ3`, TX `QDAC_IDAC`), **the RX ADCs are inside the SoC**. Samples never cross a pad, so no pad-capture route (DVP, SPI slave, I2S) can see them.
- Live goggles device tree (`logs/dt/live.dts`, pulled from `/sys/firmware/fdt`):
  - No baseband/ADC/debug node.
  - AXI DMA `dma-controller@60620000` (2 ch, block size up to 0x3fffff, disabled for Linux). The RTOS sets up a driver for it at `0x8a015b24` (IRQ 169).
  - Read live (only valid offsets; `+0x38` is write-only and aborts the bus): DMAC `CFG=0` (disabled), channels at reset defaults (CTL `0x1200`, CFG_HI `0x000e001b`/`0x000c001b`). Not in use, so not a running capture path.
  - Also present: SPI slave `spi0_s@40800000` (disabled) and CCI-400.
  - DTS-only extra: `SAR10_3_state` at `0x60632018` bit 0, `SAR10_1_2_state` at BB `0x380` bits 0–1 (two 10-bit SAR ADCs).
- Linux side: no driver, device or binary mentions ADC/IQ capture or dump. Device nodes: `bb_ap-0`, `ttybb`/`ptybb`, `remote_spi`, `rpc_dma_mem`, `ar_otp`.

**What is left that fits a hidden capture mode:**
1. **BB `0x370` bit 0.** It instantly freezes the SoC even with `0x35c`/`0x364` pointed at safe RAM. That behaviour fits a capture/DMA trigger writing to an address we have not redirected, or holding the bus.
   - Untested conditions: RTOS baseband stopped (`rtcmd stop_bb`) first; every address-like word in pages 0/3 (`0x01c`, `0x308`, `0x340`, …) redirected; the AXI DMA enabled.
   - Each failed try costs a power cycle.
2. **AXI DMA handshake scan.** The DMAC has hardware-handshake peripheral inputs, and one could be a BB sample FIFO. Enable one channel per2mem with each SRC_PER 0–15 from candidate BB FIFO addresses into a RAM buffer, and watch for data.
3. **SAR10 ADCs** (BB `0x380`, `0x60632018`). Find their result registers; they may sample the RF chip's analog RSSI/baseband output.

## 12. "Both": SAR ADC, AXI DMA handshake scan, 0x370 retry and the other 0x370 bits

- **SAR ADC ch-3 (`0x60632018` / `0x60632164`).** RTOS routine at `0x8a1ba074`:
  - It clears bit 0 of `0x60632018` (0 = enabled; the log reads "enable now"), then reads `0x60632164` twice and builds `lo8 | (hi2<<8)` (10 bits).
  - Polled live with ch-3 enabled: about 1.3 M reads/s, values 0–5 only, a floating pin/thermal channel.
  - It is a slow housekeeping ADC, not tied to the RF path. Dead end.
  - BB `0x380`–`0x39c` (SAR10_1_2 and ADC gate words) read 0.
- **AXI DMA `0x60620000` handshake scan** (`wo dmascan SRC [MS] [m]`):
  - Per→mem on channel 1 with hardware handshake, SRC_PER 0–15, source = BB gain word: no request line moved a single word in 20 ms.
  - A mem→mem positive control copied 4096 words, so the DMAC itself works.
  - No baseband block is wired to the DMAC request lines. Dead end.
- **0x370 bit 0 retry** (`goggles/t370.sh`):

  | Radio | Redirected bases | Result |
  |---|---|---|
  | stopped (`rtcmd stop_bb`) | 0x01c, 0x35c, 0x364 → RAM buffers | survived; all 3 MiB of marked buffers untouched |
  | running | same 3 | **froze** (power cycle 5) |
  | running | all 5 (0x308/0x340 too) | **froze** (power cycle 6) |

  - Held with the radio stopped (`goggles/h370.sh`, values 0x1/0x8001/0x6001/0x2001/0x4001): zero BB words change, no buffer writes.
  - Reading: bit 0 is only live while the baseband clock/datapath runs, and it hangs the bus through an address we cannot redirect (or a stall), not a DMA write into DDR.
  - Not worth more power cycles.
- **0x370 bits 1–31** (`goggles/b370.sh`, all 512 BB words, 20 rounds, bit clear vs held, radio running), in `logs/b370/`:
  - Most "changes" are just the receiver's detection blocks (`0x0d4`, `0x520`–`0x5ac` counters) updating between snapshots.
  - Real effects:
    - bit 12 sets `0x40c` gain mode 0x30→0x40 and freezes `0x51c`/`0x65c`.
    - bit 18 reverses it.
    - bits 9 / 15 freeze `0x540` / `0x740`.
    - bit 11 brings `0x53c` alive.
    - bit 25 rewrites `0x450`/`0x454`.
    - bits 26 / 29 clear bit 20 of `0x4dc`.
    - bit 31 freezes `0x45c`/`0x53c`/`0x65c` and nudges `0x5d0`.
  - **None exposes sample-rate data.**
  - Side finding: `0x560`–`0x5fc` sometimes hold random-looking words. In the earlier cfohunt snapshots this is 14.5 % of rounds, in runs of about 50–100 rounds that stay *constant* (0–2 changes per run). That is a latched block (looks like a decoder/correlator dump per detection event), not a stream.
- **Status:** the internal routes for raw I/Q tested this round (SAR, DMA request lines, 0x370 capture bit, other 0x370 bits) are closed.

## 13. Sample-rate hunt, round 4 (user: "focus on getting higher I/Q rates, not extra features")

Feature work started for the native-analog list (`native-analog-requirements.md`) is parked in `goggles/src/avlive.c`
(backup of the previous version: `avlive.c.pre-native`; built as `goggles/bin/avlive48n`, not installed). It works on the bench:
- tuning by channel name / MHz;
- line-tone band scan with two-edge confirmation (it finds R8 4/4; a false E5 response 32 MHz below fails the lower-edge check);
- edge calibration to the outer half-power point of the tone (upper edge 5927.75 for R8, = best by hand);
- runtime PAL/NTSC.

Lessons kept from that work:
- An LO without signal gives ~0.4 gain changes/ms. That is not a stall.
- Touching frame registers ~2 s after `rtcmd start_bb` hung the SoC twice. avlive now waits for a live gain loop; use `sleep 3`.
- Picture check: lower edge 5907 (noise 3.1–3.3, detail 11.9–12.0) beats 5905/5906.

Rate results:
- **`0x60608000` page** (16 fast 4-bit words, ~10–300 k changes/s): tones near 7.9 kHz and harmonics. Folded at the line rate they do not correlate with the video (fold correlation with gain −0.08…−0.15, fold p2p 0.1 vs std 1–2). Bus/QoS status. Closed.
- **Every BB word 0x000–0x5fc, every byte field** (`wo xscan`: 8192 interleaved reads per word with the gain, tuned on the slope; `logs/xscan`): only the four gain fields change (0x40c b1/b3, 0x410 b1, 0x408 b3; 100–130 k changes/s, corr 0.96 with the gain sum). Nothing else changed more than 20 times in ~19 ms. No faster or finer field exists.
- **40 MHz mode retested properly**, with a timestamped tone sweep (`avlive tsweep VTX FROM TO STEP [MS]`; `logs/ts20.log`, `ts40*.log`). The reason 9d gave for failure was suspect: the LO stayed at +10, which could sit inside a wider passband. This time ±44 MHz was swept.
  - 20 MHz reference: clean edges at −12…−8 and +8…+12 (tone score 300–970, 150–195 updates/ms), nothing beyond ±16.
  - 40 MHz: no reproducible edge anywhere in ±44 MHz. Update counts jump between neighbouring offsets and repeats, so the pin is not applied consistently in this mode.
  - Gain updates stay ≤ ~115/ms, against 195/ms in normal mode.
  - With divider 100 added, the 2×/1×-line fold ratio is 1.0–1.2 everywhere. That is the same re-read/time compression as 9c.
  - **40 MHz mode gives no extra real samples.** Closed.
- **Chain timing** (`wo ccap`, per-chain change log; `logs/ccap`): all four chains update in the same cycle, within one read (≤0.8 µs), so there is no staggered sampling to interleave. Chains are 0.73–0.91 correlated, so the sum already takes most of their noise benefit. Closed.

**Where the rate stands:** 1 gain update per ~5.2 µs (≤195 k/s), the same for all four chains. This is the only CPU-visible signal in the radio.
- Every lever tested gives no more information:
  - divider (re-reads);
  - 40 MHz mode;
  - other registers (static);
  - chain interleaving (synchronous);
  - DMA/SAR/MON_OUT/0x370 (section 12).
- The only unexplored hardware left is the powered-off blocks (`0x60636000+`, `0x60260000`, `0x40c00000`, `0x50000000+`, `0x64000000+`). Reading them hangs the SoC unless their clock/power is first enabled via the system-control block `0x60400000`, which has never been mapped.

## 14. Mapping the switched-off blocks (user: "Yes, map them")

**Identification (static):**
- `0x40c00000` = NAND/QSPI flash controller (DT). Not probed; it risks the flash.
- `0x64xxxxxx` = media cluster: sdhci, VPU, viv_dc, GMAC, DMA, MMUs.
- `0x60260000`, `0x60636000–0x6063ffff`, `0x50000000/0x51000000`: no DT node.
- No RTOS code builds an address in any of them. The `0x5xxxxxxx` hits are constants: a CPU-ID compare and init-table data.
- So the radio firmware never uses them.

**Gate controller** = `0x60630000`, not `0x60400000`, per the doraemon DTS `clock_gate` node: `<polarity addr bits>`.
- Live, on: bb (`0x60630008` bits 1, 4), Type-C, PCIe, M7 (`0x60630020` bits 8, 9, 11).
- Live, off:
  - HDMI-RX (`0x6063000c` 0–3)
  - USB3 (`0x60630018`)
  - GMAC (`0x60630030` 0, 1, 3)
  - eMMC (`0x60630034` 0–2)
  - DVP-RX (`0x6063003c` 0, 1)
  - SRAM (`0x60630040` bit 0)
- The list names only video/IO blocks and an SRAM, no radio block.

**Hardware (`goggles/mapgate.sh`, `mapgate2.sh`; SD log `/record/wo-hunt.log`):**
- Enabling the "eMMC" gate (`0x60630034` → `0xffffc000`) **hung the system**: the next SD-card write never completed. Treat it as the SD host's clock; never touch it.
- SRAM + HDMI-RX + DVP-RX + GMAC gates enabled: system fine.
- With those four on, a read of **`0x60636000` still hangs** (power cycle).
- With those four on, a read of **`0x60260000` still hangs** (power cycle).
- Not tried:
  - USB3 gate: could break the RNDIS link.
  - Codec/MIPI bits.
  - `0x5xxxxxxx` and `0x40c00000`.

**Conclusion:** the blocks stay unreadable with every safe gate enabled, and nothing in the radio firmware references them. A hidden radio sample buffer there is very unlikely. Power cycles this round: 4 (eMMC gate, 0x60636000, 0x60260000, plus the 40 MHz exit in section 13). This closes the last unexplored area from section 13.

## 15. Wide dig, all directions (user: "LOOK DEEPER", "dig in all directions, not just agc")

VTX for the carrier tests: camera unplugged. The VTX then sends a black frame with sync and a flashing OSD in the lower half, so it's mostly one steady frequency.

- **Second radio:** the device tree has an `ap6256` (BCM43456 Wi-Fi/BT) node, but there's no SDIO card, only mmc0 = SD card, and no wlan interface. **Not fitted.**
- **CEVA DSP:** its RTOS strings are all camera pipeline (YOLO, LDC, VFE, scaler). **Not radio.**
- **Decoder de-interleave buffer, order-free phase test** (`goggles/deccap.sh`, `src/pinlo.c`, built `memsnap`; data `logs/dec1..dec4`):
  - Idea: a fixed per-carrier channel phase c_k would cancel in Z[r,j1]·conj(Z[r,j2]). A steady carrier would then give high within-row coherence among its bins, whatever the column order and even with per-symbol phase correction.
  - Live video: coherence 0.050 against a random-phase null of 0.050. Expected; not conclusive on its own.
  - Black frame, LO 5893–5929 in 1 MHz steps: the decoder writes only for LO ≥ 5903.
  - Strongest "peak" (LO 5905): a flat block of about 8 neighbouring columns at 3.2× the median. No spectral line, no cross-column coherence (0.032 against a null of 0.034), no row-to-row phase coherence (0.045).
  - **The cells are equalized and normalized one by one, so a tone does not survive. Closed for good.**
- **RF8003S over SPI** (`src/rfspi.c`, RTOS protocol: SEL in BB 0x000[10:8], bytes 0, reg<<1, reg<<1, third RX byte = value):
  - BAUDR = 2000, which gives 3.7k reads/s.
  - Registers 0x6c–0x6f mirror the LO pin word.
  - Only 0x3e/0x3f change, 2–11 times per second (gain state).
  - **No fast register; a faster SPI clock wouldn't help. Closed.**
- **Latched detector block BB 0x51c–0x59c** (`src/latch.c`, data `logs/lat1`):
  - Updates once per search attempt, about every 7.1 ms.
  - 0x560.. holds small positive 16-bit decaying values (a correlator/energy profile) or random words.
  - 0x51c and 0x534–0x53c change only with the VTX present, but take the same values at LO 5917/5918/5920, so they're flags.
  - **Not samples, not a frequency estimate. Closed.**
- **RTOS strings:** `bypass_ch_mode` is a JSON key in the RF band config (struct +3, beside `e_rfbandMode`/`e_bandwidth`/`frq_band_mode`): channel mode, not an equalizer bypass. `slave capture` was already covered (it stops the search).

**Still open (best remaining lever):** the repo's equalizer-bypass sweep scored bits by IFFT kurtosis on live video, which a phase-preserving cell would also fail. The black-frame carrier gives a sharp metric: a bit that makes a spectral line appear in the decoder cells (one or two columns ≫ median) would be a real bypass. Re-sweeping BB 0x100–0x3fc with that metric is the remaining high-rate (~1.4 M cells/s) route.

## 16. Paced equalizer-bypass sweep with a black-frame tone, and the 0x370 pulse

**Sweep** (`goggles/src/eqtone.c`; outputs `/record/eqtone.out`, `/record/eqtone2.out`; write log `/record/eqtone.log`):
- Method: single-bit flips of BB 0x100–0x3fc, LO held at 5905 (word 0xaaaa6a62), VTX on a black frame (camera unplugged).
- Pacing: each write is fsynced to the SD log first; 20 ms before the write, 150 ms settle, 400 ms after restore, and the decoder must be alive before the next bit.
- Score: T = row max/mean power, Cp = column peak/median power.
- About 5,000 trials. **No freezes with this pacing.**
- Decoder stopped, then recovered on restore: 0x110:19, 0x150:2, 0x150:26, 0x20c:29, 0x2b8:30, 0x390:10 (blanks).
- 0x318:15 stopped the decoder until a radio restart.
- **Hits:** 0x2b8 bits 24–30 and 0x2bc bits 0–7 (both fields 0 at boot). Any bit gives Cp 14–1300.
  - Recheck (`goggles/fieldcap.sh`, `logs/fc1`): 78–88% of cells become exactly 0. Survivors sit on a regular grid (every 8th row, or row pairs) in a few columns, and those columns move with the LO.
  - With zeros excluded, survivors have random phase: row-step coherence equals the null (0.38 against 0.36; 0.16 against 0.17).
  - It's a pilot/cell-selection mode, not a bypass.
- **Conclusion: no single-bit equalizer bypass in 0x100–0x3fc, even with a tone metric. The decoder-buffer route is closed.**

**0x370 bit 0 short pulse** (`goggles/src/pulse370.c`, radio running, LO pinned):
- 1 ms pulse: survived. No change in 0x30140000–0x301cffff beyond the decoder's usual writes, and BB 0x300–0x37c is identical.
- 5 ms pulse: **froze**; the SD log stops at "5 ms … set now".
- So the freeze builds up within 1–5 ms of setting the bit. It's what the bit does, not how fast the write arrives. Power cycle needed.

## 17. Revisiting refused BB words with pacing (eqtone2: hold/pulse modes, gain-rate metric G)

Tools: `goggles/src/eqtone2.c`, `goggles/runeq.sh` (auto radio restart + resume, max 40), `goggles/ccbit.sh`. Outputs: `logs/eqh.out`, `logs/eqh2.out`; `/record/eqh3.out` is on the SD card.
- Metric G = changes/ms of the combined gain words over 100 ms, including transmit gaps; baseline about 38/ms.
- Swept with a healthy loop:
  - 0x104–0x1b8, 0x1f8 bits 0–5 and 7–31, 0x1fc, 0x310, 0x320, 0x324;
  - 0x370 bits 1–31, 0x000 bits 1–31;
  - 0x004–0x06c, 0x070 bits 0–5.
- **No tone hits** (no spectral line). **No faster gain loop:**
  - The five single-reading spikes (0x104:1/13, 0x14c:4, 0x000:18/26) were normal on three repeats each.
  - The higher G in the frame-program words 0x048/0x054/0x05c/0x06c was drift. With 0x05c bit 24 set, the change log shows the in-burst cadence still 5.5 µs and receive duty 0.15, same as stock.
- **Sticky gain-loop killers (until power-off; a radio restart doesn't help):** **0x1f8 bit 6**, **0x070 bit 6**. Also 0x104 bit 1 stops the loop while set, but recovers on restore.
- **Decoder stops cured by a radio restart:** 0x040 bits 4/8/17/19/20/27, 0x044 bits 1/3/4/8/11/12, 0x000 bits 2/14/17.
- 0x200 and 0x300 read 0x00090200, mirrors of BB_CTRL 0x000.
- **Incident:** `pkill -f runeq.sh` didn't stop the busybox driver. It kept restarting eqtone2 into 0x074–0x094 (frame timing) on a radio that had lost the VTX signal: the VTX camera was disconnected, and the VTX was then restarted. The goggles' displays turned off and the gain loop read 0. Stopped by PID; the last bit (0x094:0) is restored. Power cycle needed. **Stop detached sweeps by PID, driver first.**
- **Not done:** 0x070 bits 7–31 through 0x0cc and 0x0fc were measured only in the dead state (no data). The short-pulse test of 0x000:0, 0x040:3, 0x100:0, 0x104:0 is not yet run.

## 18. Dual-LO balanced discriminator (idea from the RTOS-decomp session): direct per-chip LO writes

Tools: `goggles/src/rfspi.c` gained `w` (RTOS write protocol: 0x80, reg<<1, val) and `lo` (both chips' 0x6c–0x6f plus BB 0x0d8/0x0d4). New `goggles/src/chact.c` gives per-chain activity (c0 = 0x408 b2+b3, c1 = 0x40c b0+b1, c2 = 0x40c b2+b3, c3 = 0x410 b0+b1). Logs: `logs/lo1.log`, `logs/dualA.log`, `logs/dualB.log`.

- RF 0x6c–0x6f = the LO word in byte order int, frac MSB..LSB. Both chips always hold the same value.
- The BB pushes LO-slot values into **both** chips. Slot table:
  - 0x0d0 = 0xbbbb5b61 (5841.5 MHz)
  - 0x0d4 = hop
  - 0x0d8 = RX pin
  - 0x0e8 = 0x11115161 (5839 MHz)
  - 0x0f8 = 0x5555955f
  - 0x0dc/0x0e0/0x0e4/0x0ec/0x0f0/0x0f4 = 0x4f
- Pushes happen on slot events, not continuously. After an earlier pin, a new 0x0d8 pin may not reach the chips at all (5927 pin: chips stayed at 5841.5). This is likely the "pin stops working" effect, and it means some earlier "5927" measurements ran at 5841.5.
- **Direct SPI writes to one chip's LO are accepted (readback OK) but overwritten in under 0.3 s**: both chips are found at a hop value, then back at the pin.
- Pinned at 5905, chains run at about 2300–5800 changes/100 ms. Detuning chip 7 (or chip 5) to 5500 gives only a uniform ±20% drift on all four chains. No chip-to-chain map is visible, because the write doesn't last.
- **Status:** dual-LO is blocked until the BB can be told to push per-chip LOs or to stop pushing. That's a question for the decompile (who drives the LO push; are there per-chip slot/select fields; what is 0x4f in the slot table; BB 0x000[10:8] idle select = 2).

## 19. BB 0x0c0 test (stop the hardware LO push) — negative

Logs: `logs/c0s.log`, `logs/c0m.log`, `logs/c0f.log`, `logs/c0n.log`. 0x0c0 was 0x880c8900 at boot and was restored after every step; BB 0x000 bits 0/3 were never touched.

- **Chip mask 0x0c0 bits 19:18 = 2** (0x88088900):
  - Both chips keep receiving identical LO pushes. A sel-7 LO write to 5500 was overwritten within 0.3 s.
  - All four chains stayed alive. c0 halved for about 300 ms, then recovered with the mask still at 2. No clean chain→chip map.
- **Bit 24** (0x890c8900), with the LO pinned:
  - Pushes continue and the sel-7 write is gone at the first readback.
  - The gain loop runs normally.
- **Bit 24 without pinlo** (to rule out 0x0d8 writes triggering pushes): the sel-7 write held for one readback, then was overwritten within 0.5 s by the firmware's slot events (0x0d0 = 5841.5, 0x0e8 = 5839).
  - One readback returned a garbled byte (`c5 00 51 11 11`): our SPI read collided with a hardware push. The hardware shares the SPI path, so racing it isn't safe.
- **Dual-LO by per-chip SPI writes is blocked.** Neither candidate bit stops the hardware push. It would need the BB's push-enable (not yet found) or per-slot chip selection (none in the slot table).
- **Side finding (avlive):** with only 0x0d8 pinned, the chips alternate between the pinned RX LO (5905) and the 0x0d0 working-frequency slot (5841.5) every few hundred ms. So the radio spends part of the time off the VTX. Pinning 0x0d0 (and maybe 0x0d4) as well could raise the useful receive time.

## 20. Pinning 0x0d0/0x0d4 as well as 0x0d8 — no gain

Tool: `goggles/src/pinlo2.c` (holds several LO slots, restores them). Script: `goggles/pin3.sh`. Data: `logs/p3/`, `logs/p3.log`. Fresh radio restart before each condition; LO 5905; VTX with camera.

| Pinned | Chips on pin (30 reads) | RX duty | Updates/ms | In-burst median |
|---|---|---|---|---|
| 0x0d8 | 26/30 | 0.57 | 76 | 5.6 µs |
| 0x0d8 + 0x0d0 | 26/30 | 0.56 | 73 | 5.8 µs |
| 0x0d8 + 0x0d0 + 0x0d4 | 26/30 | 0.60 | 78 | 5.2 µs |

- No meaningful difference. The remaining off-pin readings are probably TX slots (0x0e8+4i), which must not be pinned.
- **What matters is the radio state:** right after `stop_bb`/`start_bb` the duty is about 0.57 (76 updates/ms). In the degraded state after many pins and restarts (section 17, `logs/cb1`), it was 0.15 (25 updates/ms). avlive should restart the radio first (already in memory) and maybe re-check duty periodically.

## 21. BB 0x190 / single-tone recipe vs the LO push — negative

Log: `logs/st1.log`.
- Live 0x190 = **0x80000f06**: the post-calibration value. Bits 12–15 are **already clear** (boot value 0xbf04 per the decompile), yet the hardware LO pushes run. So "clear 0x190 bits 12–15" can't be the push-off switch.
- Full bb_ctl single-tone recipe applied with the LO pinned at 5905: 0x190 = 0x80020f0e (bits 17 and 3 set), 0x0c0 bit 24 set, 0x1a8 = 0 (was 0x028f5c29).
  - The chips still alternate between 5841.5 (0x0d0) and 5905, and a sel-7 LO write to 5500 is gone at the first readback.
  - One readback collided with a push (`00` byte). The gain loop is normal.
  - All three registers were restored and verified.
- **Dual-LO status: closed with what we know.** No register tried so far (0x0c0 bits 24 and 19:18, 0x190, 0x1a8) stops the BB's hardware LO push into both chips. Per-chip LO stays impossible from Linux.
- Practical note: `tools/uartrun.py` command lines over about 1 KB get truncated by the console. Put long sequences in a script served over HTTP.
- Decompile slot-sequencer trace (rtos-decomp/iq-methods.md, last section): 0x0d0 = broadcast (BR) freq, 0x0d8+4i = RX, 0x0e8+4i = TX, 0x0d4 = hop. The sequencer is software (ar_bb_freq_machine_handler) rewriting the slot words; the hardware pushes the selected word to every enabled chip. Single-tone mode stops pushes only because it clears BB 0x000 bit 0 (halts the BB). **Dual-LO is closed.** Untested lead: 0x1fc nibbles 12–27 look like a lane/chain map; remapping one lane might give the chain→chip map.

## 22. BB 0x1fc remaps: chain→chip split found

Script `goggles/lane.sh`, log `logs/lane2.log`. Live 0x1fc = 0x43300000 (the AR9201_Codec_REE_V1_0 DT variant). Each value was held about 0.4 s and restored and verified after each step. LO pinned at 5905, VTX with camera. Base: chain means 58/55/55/59, changes 3300/2000/4300/5500 per 100 ms.

| 0x1fc | Bits 20–21 | Bits 24–25 | c0 / c1 mean | c2 / c3 mean | Changes per 100 ms |
|---|---|---|---|---|---|
| 0x43300000 (stock) | 3 | 3 | 58 / 55 | 55 / 59 | 3300 / 2000 / 4300 / 5500 |
| 0x43100000 | 1 | 3 | same as stock | same as stock | same as stock |
| 0x43000000 | 0 | 3 | **37 / 46** | **84 / 83** | **7600 / 7600** / 3200 / 3000 |
| 0x43200000 | 2 | 3 | **37 / 46** | **86 / 89** | **7500 / 7500** / 2500 / 3100 |
| 0x40300000 | 3 | 0 | **75 / 73** | **9 / 22–61** | erratic; c2 near the gain floor |

- **Bit 20 is the switch** (1 or 3 = stock; 0 or 2 = split). With it clear, chains c0 and c1 move together and c2 and c3 move together, in opposite directions: about −20 gain steps on c0/c1, +30 on c2/c3. That gives a clean pairing: **{c0, c1} and {c2, c3}**, almost certainly one RF chip each.
- With bit 20 clear, c0/c1 change about 7600 times per 100 ms, roughly 2.3× the stock activity, with identical counts. Possibly one chip's input (or ADC/RX path) is routed to both of the other pair's chains, or the codec routing changed. Not yet known whether the image is better or worse.
- Clearing bits 24–25 (the single-tone change) pushes c2 almost to the gain floor (about 9) and raises c0/c1: a different routing, again split by pair.
- All changes recover instantly when 0x1fc is restored.

## 23. 0x1fc bit 20 cleared: line-tone check

Script `goggles/b20.sh`, analysis `tools/chansnr_cc.py`, data `logs/b20/`. Captures alternated stock, cleared, stock, cleared. Each capture is 131072 events (the `wo ccap` buffer cap): about 1.5 s stock, 0.85 s cleared. 0x1fc was restored and verified.

| | Update rate c0 / c1 / c2 / c3 (k/s) | All-chain update rate | Line-tone SNR, mean of h1–8 (sum of chains) |
|---|---|---|---|
| Stock, run 1 | 32 / 53 / **3** / 49 | 86k/s | 6.4 dB |
| Cleared, run 1 | 78 / 42 / **70** / 83 | **150k/s** | 4.3 dB |
| Stock, run 2 | 33 / 52 / **4** / 47 | 83k/s | 1.5 dB |
| Cleared, run 2 | 81 / 35 / **74** / 88 | **156k/s** | 3.5 dB |

- **c2 is almost static in stock (about 3k updates/s).** With bit 20 cleared it becomes a live chain (about 70k/s) and carries the line tone at the same SNR as the others. So it's a real input, not noise.
- The all-chain update rate rises about 1.8× (85k → 150k/s). Per-chain line-tone SNR stays the same within the large run-to-run spread (1.5–6.4 dB stock), so the line-tone metric can't tell the two apart.
- Next: an avlive picture A/B with bit 20 cleared, using all four chains, to see whether the extra updates show up as picture detail.

## 24. avlive A/B, stock 0x1fc vs bit 20 cleared: no detail gain

Script `goggles/avb20.sh`, data `logs/avb20/` (montage `ab_montage.png`: left stock, right cleared; top 48 cells, bottom 96 cells). Each run is 8 s after a fresh radio restart. 0x1fc was restored and verified after each run. All runs locked (phase error ≤ 0.03 line).

| Run | Noise (frame-to-frame) | Detail (gradient) | Contrast |
|---|---|---|---|
| Stock 48, run a | 3.42 | 9.42 | 56.5 |
| Cleared 48, run a | 5.02 | 8.83 | 59.0 |
| Stock 48, run b | 3.24 | 9.18 | 59.1 |
| Cleared 48, run b | 3.14 | 8.41 | 57.2 |
| Stock 96 | 3.66 | 5.22 | 60.7 |
| Cleared 96 | 3.74 | 5.04 | 60.3 |

- No gain in horizontal detail (gradient 5–8 % lower when cleared), and noise is the same within run-to-run spread.
- By eye, the cleared mean frames show slightly less horizontal streaking, but the same blur.
- **The extra c2 updates are correlated with the other chains (same gain-loop bandwidth), so they add no independent samples.** Bit 20 isn't a resolution lever. Keep it stock; the {c0,c1}/{c2,c3} pairing is the useful result.
- Sample identity, from the §23 captures (`logs/b20`): with bit 20 cleared, c0 and c1 match sample for sample only 22–25 % of the time (2 % stock), and their correlation is 0.70–0.93, about the same as stock. So c0 and c1 aren't a copied single source, just more strongly coupled.

## 25. Per-chain power/SNR words (BB 0x470–0x4ac, 0x4f0, 0x504): dead or slow

Tool `goggles/src/pwr.c` (change counts with 0x230 bit 7 held clear or set; 0x230 and 0x0d8 restored), scripts `goggles/pwr.sh` and `pwr2.sh`, logs `logs/pwr1-3.log`. LO pinned at 5905, VTX on.
- 0x230 = 0x0a001dd4 (bit 7 set in stock).
- **0x470–0x4ac read 0x00000000 the whole time**: bit 7 stock, held clear for 1 s, held set, or toggled clear→set like FUN_8a07cd1c. Gain word 0x408 changes at 47–52 per ms in the same loop. These words aren't filled on this board/mode.
- 0x4f0 (16-bit) changes about 20 times/s with 0x330 = 0x00800008 (bit 2 already clear). 0x504 is static.
- 0x51c changes slowly (status). The 0x460–0x51c dump is in `logs/pwr2.log`.
- **Closed:** no quantity here is faster than the gain index.
- Tool note: the CNTVCT read in pwr.c jumped when the thread migrated between cores. Use clock_gettime, or pin the CPU as avlive does.
- Decompile: 0x470–0x4ac/0x4f0 are per-burst digital decode stats (per-chain SNR/EVM) packed by the FCH-decode handler FUN_8a057358; 0x460–0x46c are decode-error counters and 0x504 is a TX-stream counter. They're zero with an analog source by design.

## 26. BB 0x1a4 (per-chip RF reg 0 mirror?): no effect

Script `goggles/r1a4.sh`, logs `logs/r1a4.log` and `logs/r1a4b.log`. LO pinned at 5905, VTX on.
- Stock values:
  - BB 0x1a4 = 0x74743434, 0x1a0 = 0x340104a0;
  - RF reg 0 = 0x74 on both chips (an occasional 0x00 read is an SPI collision);
  - RF 0x2d = 0x00 and 0x37 = 0x00 on both chips.
- Each byte of 0x1a4 was changed in turn (0x74 → 0x7c in bytes 3 and 2, 0x34 → 0x74 in bytes 1 and 0), held for about 1.5 s, then restored and verified.
- **RF reg 0 stayed 0x74 on both chips in every case,** and chain activity and means were unchanged within spread.
- 0x1a4 is a firmware-side mirror or a TX-state value (reg 0 never read 0x34 during RX), not a per-chip RX control. **Closed.**

## 27. Gain-loop setup values (0x120, 0x124, 0x1a8, 0x1ac): no picture gain

Scripts `goggles/lp3.sh`, `c120.sh`, `av120.sh`; logs `logs/lp3.log`, `logs/c120*`, `logs/av120*`. Each value was held about 0.7 s, then restored and verified, with a gain-loop alive check after each. No freezes.
- Live values differ from the init table: 0x120 = 0x54606c78 (init 0x58708098; the bytes step up evenly by 0x0c, like a threshold ladder), 0x124 = 0x250a2348, 0x1a8 = 0x1ac = 0x028f5c29.
- **No effect:**
  - 0x124 low byte 0x24, 0x124 byte 1 0x12 or 0x46;
  - 0x120 = 0x48546066 or 0x606c7884;
  - 0x1a8 or 0x1ac = 0.02 or 0.005.
- **0x124 low byte 0x90:** the loop freezes at gain 38 on all chains while it's set and recovers on restore. It's a gain-loop limit or target.
- **0x120 = 0x58708098 (init value):** chain activity rises about 2.2× on all four chains (all-chain updates 70k → 160k/s), and means rise about 6 steps. Line-tone SNR is unchanged (4.1/3.3 dB against 4.2/4.2 stock).
  - avlive A/B: detail 8.5/4.5 against 9.7/5.0 stock, and contrast drops. Tracking is worse: one 48-cell run lost lock (noise 15, detail 3).
  - The faster changes are dithering between thresholds, not new information. **Closed.**
- With this, every decompile lead is closed (§19–27).

## 28. Vendor BB config and live RF registers vs the init table

- The RTOS loads `/local/factory/baseband/bb_factory_cfg.json`, copied to `logs/bbcfg/`. It's vendor/device data with MAC addresses: keep it local and out of git.
  - It has **no `stru_EK_2t2r_bb_reg` override list**, so there are no vendor BB tweaks on top of the init tables.
  - It holds the 128-byte `rf8003s_init_reg` and `rf8003_init_reg` tables, the mode table and channel tables.
- Mode enums from the JSON:
  - **slot_bw: 0 = 1.25, 1 = 2.5, 2 = 5, 3 = 10, 4 = 20, 5 = 40 MHz.** So the stock slot_bw 4 is **20 MHz** and code 5 is 40 MHz (the decompile's "4 = 10, 5 = 20" was off by one).
  - The 12.7 frame mode (`sys_init_cfg_mod_b_12p7`) uses slot_bw **3 = 10 MHz** with TX1_RX2, so 10 MHz is a vendor-supported mode (configured for the 2.4 GHz band there).
  - The 7.1 mode (stock) is 20 MHz, TX2_RX4_0: 4 RX chains, consistent with two chains per chip.
- Live RF registers against the init table (`goggles/rfall.sh`, `logs/bbcfg/rf5.txt` and `rf7.txt`). Changed at runtime, identical on both chips unless noted:

  | RF reg | Init | Live | Notes |
  |---|---|---|---|
  | 0x00 | 7c | 74 | chip 5 also reads 3c (bit 6 clear, probably its TX state) |
  | 0x03 | c0 | c2 | |
  | 0x11 / 0x12 | 80 / a0 | c0 / c0 | |
  | 0x3c / 0x3d | 13 / c0 | 17 / 12 | |
  | 0x3e | 44 | 44 / 6c | live status |
  | 0x3f | 01 | 41 (chip 5), c3 / c1 (chip 7) | live status, differs per chip |
  | 0x40 | 7c | 74 | |
  | 0x65 / 0x66 / 0x67 | 40 / 10 / 10 | 10 / 1a / 0c | calibration or filter codes? |
  | 0x69 / 0x6a / 0x6b | 00 / ad / ad | 01 / be / be | |
  | 0x6c–0x6f | — | LO word | |
  | 0x7e | 37 | 3f | |

- **Idea (untested): per-chip channel-filter tuning instead of per-chip LO.** The BB pushes only the LO. If one of the runtime-set registers (0x65–0x67, 0x69–0x6b or 0x11/0x12) sets the analog channel filter's cutoff, writing it differently on each chip over SPI would put the VTX on a different filter slope per chip: the dual discriminator by another route. That needs a paced per-register write test on one chip, watching that chip's pair ({c0,c1} or {c2,c3}).

## 29. Per-chip RF filter test (0x11/0x12, 0x6a/0x6b on the sel-7 chip): negative

Script `goggles/rff.sh`, log `logs/rff.log`, captures `logs/rff/`. LO pinned at 5905, VTX on. Each write went to the sel-7 chip only (SD log first via rfspi), and was restored and verified afterwards. The final readback on both chips is stock (c0/c0, be/be).
- **Writes take, but don't last.** 0x11/0x12 = b0 or d0 and 0x6a/0x6b = ae or ce read back right after the write, yet are back at stock (c0, be) by the next readback, about 1.5 s later.
  - Reads of 0x6a/0x6b during that window returned 28/38, 3f and 00: collisions with a hardware/chip write.
  - In the base read, chip 5's 0x6a/0x6b read **ae/ae** while chip 7 read be/be, so the value differs per chip. It's probably a per-frequency VCO/calibration value refreshed together with the LO push.
- **No chain-pair split while held.** Chain means and changes were unchanged within spread in the 300 ms after each write. In the 1.5 s captures, pair means were identical to base (83.4 / 81.9) and pair line-tone SNR was 2.3–4.5 dB against 1.8–2.8 base.
- Side note: after a few of the restore writes, only the {c2, c3} pair dipped briefly (means 46–17), which suggests **sel-7 chip = {c2, c3}**. That's weak evidence; it fits the init order sel 5 then sel 7 = c0/c1 then c2/c3.
- **Closed:** neither candidate is a per-chip filter control that survives, and while held they don't change the slope.

## 30. Pair-aware chain combining (offline): no reliable gain

Tool `tools/combine_cc.py`, run on five stock captures (`logs/b20/stock1-2`, `logs/c120/stock1-2`, `logs/rff/base`). Metric: line-harmonic SNR, mean of h1–8 (dB).

| Capture | Equal sum (avlive now) | c0+c1 | c2+c3 | Without c2 | "Optimal" weights |
|---|---|---|---|---|---|
| b20 stock1 | 6.4 | 6.3 | 6.0 | 6.5 | 5.5 |
| b20 stock2 | 1.5 | 1.3 | 2.4 | 1.5 | 3.5 |
| c120 stock1 | 4.2 | 3.7 | 4.9 | 4.3 | 3.9 |
| c120 stock2 | 4.2 | 3.8 | 4.6 | 4.4 | 3.6 |
| rff base | 2.4 | 1.8 | 2.8 | 2.8 | 4.3 |

- The SNR-optimal weights (R⁻¹s per capture) flip sign from capture to capture, so they fit noise, not a stable chain-quality difference. No combination beats the equal sum consistently.
- c2+c3 alone is 0.4–0.9 dB above the sum in 4 of 5 captures, which is within this metric's run-to-run spread (1.5–6.4 dB).
- The chains are 0.7–0.9 correlated (§23), so combining can't add much: they follow one gain loop. **avlive's equal four-chain sum stays.** No avlive change was made.

## 31. Fresh vs degraded radio: no degradation in normal use

Scripts `goggles/snap.sh`, `trk.sh`, `postav.sh`; analysis `tools/snapdiff.py`; data `logs/snap/`. Read-only apart from the LO pin and one avlive run.
- After a fresh restart, receive duty measured once a minute for 15 minutes with the radio idle (pin applied only during each 1.5 s capture): **0.62–0.68 throughout** (108–120 updates/ms). No decay.
- After one 8 s avlive session with no restart: duty 0.59, then 0.65–0.69 at +30, +60 and +120 s. No decay.
- Tuning check afterwards: gain sum 165.6/165.7 pinned at 5905 against 61.7/62.1 at 5500. **Fully tuned.**
- The fresh/late snapshot diff shows only detector/status words: 0x0d4 hop, 0x404, 0x450/0x454, the 0x520–0x530 and 0x558–0x59c latch blocks (plus their 0x6xx/0x7xx mirrors). RF chip 7 differed only in 0x3f, 0x66 (TX power) and 0x6a/0x6b (per-frequency cal). Nothing that would explain a duty loss.
- **Conclusion: the degraded states (duty 0.15 in §17; "untuned" in §10) came from heavy register experiments (sweeps, many pins/restarts, bit flips), not from time or normal avlive use.** One stop_bb/start_bb before avlive is enough; no periodic refresh is needed.

## 32. BB SRAM survey and de-interleave buffer refresh rate

Script `goggles/sram.sh`, data `logs/sram/` (vtx.bin, far.bin, dl.bin, dl2.bin).
- 0x30140000–0x3016ffff: all zero.
- 0x30170000–0x30193fff: the de-interleave buffer (147456 B). It differs completely between the VTX pin and the far pin.
- 0x301a0000–0x301cffff: 192 KB of high-entropy static data, identical at the VTX and far. Decoder tables or stale decoded bits, not samples.
- **Refresh rate of the de-interleave buffer, with the LO pinned on the VTX:** in 40 snapshots 50 ms apart, it refreshed only at t = 1.01, 1.06 and 1.23 s (irregular, a few times per second). In 12 snapshots 1 s apart, it changed every time.
- **What this means for "climbing the ladder":** each refresh holds one frame's worth of cells (288×192). At 20 MHz that's roughly 3 ms of signal, about 45 video lines, and it arrives only a few times per second, irregularly (triggered by sporadic false detections on the analog carrier). **Even a perfect pre-equalizer version of this buffer would give short fragments, not continuous live video.** The buffer route is capped by the decoder's trigger rate, not just by the equalizer.
- Decompile answer (2026-12-19): no un-equalized stage is reachable.
  - ce_crt_config is channel *evaluation* for frequency selection, not channel estimation.
  - Golden mode is a fixed-channel production test.
  - BB SRAM holds only three buffers: TX interleaver (base 0x01c), RX deinterleaver (0x308) and HARQ LLRs (0x340). All are post-equalizer.
  - path_test is a decoder-path selector.
  - There's no RX IQ/ADC/FFT capture anywhere in the RTOS.
  - The 0x000 high byte (golden-mode field) was already covered bit by bit in the §17 paced sweep.
  - **The OFDM-ladder route is closed.**
- M7 check (read-only): no remoteproc/rpmsg, no M7 lines in dmesg, no M7 partition in /proc/mtd. The only DT hit is `m7_mux`, a fixed-clock node feeding i2c/spi/uart clocks. **The M7 isn't used on this product; the M7 route is closed.**

## 33. RF8003S register bit sweep (chip 5): no data-rate lever

Tools `goggles/src/rfsweep.c` (paced single-bit sweep with SD log before each write, LO pinned at 5905, 100 ms chain measurement, restore, alive check), `goggles/runrf.sh` (driver), `tools/rfsweep_an.py` (robust-z flags), `goggles/src/rfhold.c` and `goggles/rfcand.sh` (hold a value by rewriting every 0.5 ms during a capture). Data `logs/rfsw/rf5.out`, `logs/rfc/`.
- 992 trials (registers 0x00–0x7f except the LO bytes 0x6c–0x6f). **No dead loop, no freeze.**
- **About 100 of 124 registers don't keep a written bit** until the 150 ms readback: chip self-calibration and hardware rewrite most of the register file.
- **Chip 5 feeds chains c0 and c2:**
  - these bits drive exactly c0 and/or c2 to the gain floor (5–10): 0x06 bits 3–4, 0x07 bits 2–3 (c0 only), 0x0b bits 2–3 (c2 only), 0x0f bit 6, 0x10 bit 4, 0x22 bit 7, 0x5d bits 6–7, 0x61 bits 4–5, 0x64 bits 5/7, 0x68 bit 6 and 0x70 bit 0;
  - c1 and c3 never react.
  - So the pairing from §22 ({c0,c1}/{c2,c3}) was the 0x1fc routing, not the chip map.
- Transient "all chains very active" hits (0x03 bit 6, 0x12 bit 1) and level shifts (0x4a bit 7, 0x4d bit 6, 0x46 bit 2/4, 0x64 bit 3, 0x78 bit 7, 0x61 bit 6) were held with rfhold during ccap captures. **Every one gave per-chain line-tone SNR at or below baseline** (0.8–5.5 dB against 3.3–5.4), and none raised the update rate beyond baseline (sum 100–131k/s against 142–152k/s).
- Conclusion for chip 5: the register file holds RX-path enables, gains and calibration, but nothing that turns the gain loop into a faster or phase-carrying observable.

## 34. RF8003S register bit sweep (chip 7): same picture

Data `logs/rfsw/rf7.out` and `logs/rfc7/`, from 992 trials. No dead loop.
- **Chip 7 feeds c1 and c3.** The same bit families as chip 5 (0x06, 0x07, 0x0f, 0x13, 0x15, 0x68 bit 6, …) drive c1 and/or c3 to the gain floor. Chip map: chip 5 = {c0, c2}, chip 7 = {c1, c3}.
- Chip 7 has its own values: 0x61 = 0x02 (chip 5: 0x00) and 0x6b = 0x2c.
- **0x61 (chip 7):** setting bit 2 (0x02 → 0x06) lowers c1/c3 gain from about 40 to 21–31.
  - The loop is seeing more input power, so this is probably front-end gain.
  - Chain updates rise 3.6× (c1) and 1.4× (c3), sum 189k/s against 141–168k/s at baseline.
  - Per-chain line-tone SNR 5.7/5.4 dB, against 2.1–4.7 dB at baseline. This is **the only result in the whole sweep at or slightly above baseline.**
  - It's still the same ~100 kHz gain-loop observable with no phase: a slightly better-fed loop, not a new data path.
- Other held candidates (0x61 = 0x12, 0x34 bit 7, 0x36 bit 1, 0x70 bit 0, 0x1b = 0xc0, 0x56 = 0x11, 0x6b = 0x0c): at baseline or below.
- **Conclusion:** the RF8003S register file (both chips, all 124 non-LO registers, every bit) has no test or monitor mode that turns the gain loop into a wideband or phase-carrying output. Most registers are rewritten by calibration within 150 ms.
