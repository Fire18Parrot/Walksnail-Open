# Native analog on Walksnail V1 goggles, no extra hardware: everything it takes (2026-12-19)

This list is compiled from the session notes (sections 1–12), the repo research
(`docs/analog.md`, `analysis/rtos-iq-hunt.md`, `analog-live-quality.md`, `rf-signal-chain.md`)
and the goggles' installed state.

## The one fact that shapes everything

The radio's ADCs are inside the AR9201 and their samples never reach anything the CPU, DMA or a pad can read.

The fastest signal software can see is the AGC gain loop: about 190 k updates/s, which is
12–16 samples per line, envelope only. Every software route to raw I/Q tested so far is
closed (list in section C). So native analog means **the gain-loop receiver (`avlive`) turned
into a complete product**, with its fixed limits:

- greyscale;
- about 12–16 samples per line;
- no audio.

Section A is what that product still needs; all of it is doable in software. Section B is
what software cannot reach. Section C is what is left to try for raw I/Q.

---

## A. Needed for a usable analog mode (all software, all reachable)

| # | Need | Status | What is missing | How |
|---|---|---|---|---|
| A1 | **Receiver tunes reliably** | **Done.** The baseband restart before avlive is installed in `/local/plugins/analog/start.sh`. | Nothing. | Keep `rtcmd stop_bb/start_bb`; never `kill -9`. |
| A2 | **Any channel, not just 5917** | LO word formula known (`x=f/60`, int + byte-swapped 24-bit fraction), but only R8 has been tested. The 5100–6400 sweep was done in the untuned state, so it proves nothing. | Proof that the LO tunes across the whole 5.6–6.0 GHz band table. The best offset per channel (+11 MHz upper edge / −10 MHz lower edge, SIGN ∓1) may shift. | Move the VTX to R1/F1/E1/A1 etc. After a BB restart, sweep the LO ±15 MHz and read the mean gain (edge curve as in `analog-live-quality.md`). |
| A3 | **Auto edge calibration** | Done by hand: 5927.8/5928 upper, 5907 lower. The VTX drifts, so a fixed pin goes stale. | Code that finds the steepest point of the filter edge at start. Optional: track it slowly. | At start: 1 MHz steps over ±6 MHz around the channel, take the mean gain, pick the max slope, pin there. About 1 s. |
| A4 | **Channel scan / band table** | None. | Standard tables (A, B, E, F/Fatshark, R/Raceband, L), and a scan that finds the VTX. | Mean four-chain gain at each channel centre (tuned ~115–130, empty ~165–175). Strongest channel wins, then A3. |
| A5 | **PAL** | avlive assumes NTSC: 15734.5 Hz, 525 lines (`avlive.c` lines 80, 141, 177–221). | PAL timing: 15625 Hz, 625 lines, field 312.5. Auto-detect. | Make 525 / 15734.5 / 262 variables. Detect from the line-rate peak in the first second (15.63 vs 15.73 kHz). Needs a PAL camera for the test. |
| A6 | **Sensitivity / range** | Bench only: VTX on a dummy load about 1 m away. Unknown at range. | Range test. Possibly a better combiner. | Walk test with a real antenna/VTX. Then try per-chain weighting (avlive sums all four chains; weighting by each chain's line-rate SNR = diversity combining). |
| A7 | **More receive time** | avlive shortens the goggles' broadcast slot, so it receives about 88 % of the time. | Whether TX can be stopped entirely without freezing the frame engine (values above `0x8000` freeze it). | Careful test of BR-slot values below the current one. The repo warns about frame-type and `>0x8000` writes. |
| A8 | **Menu integration** | Plugin exists (`/local/plugins/analog`, mod-menu start/stop); start and stop from the mod menu confirmed on a V1 (2026-12-31). | Plugin start/stop test, channel picker in the mod menu, saved last channel. | Test `pluginctl start/stop analog`. Have the mod menu write `/record/analog/args.txt` from A4. |
| A9 | **OSD** | None. | Channel, signal level, lock state on screen. | Draw into the avlive framebuffer. avlive already has the mean gain (signal) and the lock error. |
| A10 | **DVR** | None. | Record to SD. | Write the 48×480 grey frames (small) to `/record`. Encode on the PC or with the goggles' encoder later. |
| A11 | **Safe start/stop** | Boot guard (uptime < 90 s) and SIGTERM restore exist. | Automatic recovery if the radio freezes. | If avlive reports "no gain changes", run `stop_bb/start_bb` and restart. |
| A12 | **Clean-up** | The launcher still has an `avlive-stack` mode (mode file = `plain`, so it is unused). | Remove the dead mode. | Drop it from `start.sh` and the SD card. |

## B. Fixed by the silicon (no software route)

| Want | Why it can't be done |
|---|---|
| More than about 12–16 samples per line | The AGC averages about 8–10 µs inside the chip. The divider `0x606320b8` only re-reads the same samples (9c), and 40 MHz mode kills the envelope (9d). |
| Colour | Needs the 3.58 MHz subcarrier; the gain path stops near 100 kHz. |
| Audio | The 6.5 MHz FM subcarrier, same reason. |
| True FM demodulation (better SNR than slope detection) | Needs phase or I/Q; there is no frequency-offset register that updates fast (`0x558`/`0x55c` update about every 67 ms). |

## C. Raw I/Q: what is closed and what is left

**Closed, with evidence:**

- **Baseband register file:** no sample register; the full address space was swept.
- **Pad routes:** MON_OUT readback (GPIO / UART / I2C can't see alt-function pads, proven by the UART5 loopback). `rf_cali` pads, the debug SPI ports, DVP and I2S also give nothing.
- **AXI DMA:** no baseband request lines.
- **SAR ADCs:** housekeeping only.
- **CEVA DSP:** no firmware, wrong cluster.
- **Decoder buffers:** de-interleave and packet buffers give frequency cells and decoded data only.
- **Energy detector:** one reading per 7 ms frame.
- **RF chip registers:** no PLL or test output exposed.
- **Clock divider and 40 MHz mode:** see section B.
- **`0x370` bits:** bit 0 freezes the chip while the radio runs; bits 1–31 only switch modes.

**Left, low chance, in cost order:**

1. **`0x60608000` page:** 8 of 16 words change within 1 ms, never characterised (repo, `rtos-iq-hunt.md` "Linux-side probe"). Cheap, read-only: check its update rate and line-rate content with the VTX on.
2. **Switched-off blocks:** `0x60636000–0x6063ffff`, `0x60260000`, `0x40c00000`, `0x50000000+`, `0x64000000+`. Reading them hangs the chip, so they would first have to be powered or clocked on through the system-control block `0x60400000` (never tried). Each failure costs a power cycle. `0x606a0000` has already been checked and is empty.
3. **Chip-0 RF register sweep:** only chip 1 was swept. This would mainly find RX controls, not samples, because the ADCs are on the SoC side.
4. **The latched `0x560–0x5fc` block** (section 12): it changes once per detection event, so it can't be a stream unless something makes it refresh faster.

---

## Suggested order

1. **A2 + A3:** the other bands and auto edge calibration. These decide whether analog works on any channel.
2. **A4:** channel scan.
3. **A8 + A9:** menu channel picker and OSD.
4. **A6:** range test with a real VTX.
5. **A5:** PAL, if a PAL camera is available.
6. **A10–A12.**
7. **C1** as a quick side check (read-only); **C2** only if accepting power cycles again.
