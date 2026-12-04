# V1 RF hardware — rigorous reassessment

Scope: what the Walksnail Avatar HD Goggles **V1** radio can and cannot do, with
alternative video reception as the question. Evidence priority: extracted
firmware (`a7_rtos.bin`, `bb_factory_cfg.json`, kernel, DTB) then vendor/
community silicon data. Each claim is tagged **[C]** confirmed, **[I]** strong
inference, or **[S]** speculation/unknown.

---

## 0. Verdict (short)

The V1 is a **proprietary Artosyn digital OFDM FPV transceiver** (2.4 GHz and
5.8 GHz, 1.25–40 MHz, BPSK–256-QAM, LDPC+HARQ, 2-chain TX2/RX4 MIMO). It is a
capable *digital* radio, but a **closed, Artosyn-specific PHY**.

- **DJI O3/O4, RubyFPV, OpenIPC/WFB‑NG: not receivable.** They are different
  PHYs (Leadcore/LTE‑derived, and 802.11/WiFi respectively). Shared frequency
  bands do not imply waveform compatibility.
- **A custom A7 firmware can reconfigure the demod and add a new MAC/protocol
  above the demodulated-packet interface, but cannot implement a different PHY**
  — the OFDM demodulator/FEC is hardware.
- **Analog FM video: not possible through the existing RF path.** The front end
  downconverts, but the baseband digitises and hardware-demodulates OFDM; there
  is no accessible IF/ADC output and no analog FM discriminator/detector.
  RSSI/AGC exist as *scalars*, not as a recoverable analog video signal.

The rest of this document is the evidence, and the specific unknowns that could
change a conclusion.

---

## 1. Silicon identification

**[C] The SoC is Artosyn AR9201** (`artosyn,sirius-9201-smart-usbcam` in the
V1 DTB; `AR9201/AR8211` family per vendor/community). It carries the ARM Cortex‑A7
cluster (one A7 runs Linux, one runs the `a7_rtos` baseband firmware) and CEVA DSP
cores.

**[C] The RF transceivers are Artosyn `AR8003` and `AR8003S`** — the firmware
names `rf8003_init` (`0x8a07df54`), `rf8003s_init` (`0x8a096364`),
`RF8003s_CalcSweepRegTable` (`0x8a082f98`), `RF8003xCalcFrq2Register`
(`0x8a0830ec`), `close_second_rf8003s`. They are **not** the similarly named
parts:
- `AR8030` — a discrete **USB** radio chip (fpvOS/Open8030, Caddx Ascent); not
  the AR9201's SPI RF.
- `AR8031`/`AR8035` — **Atheros/Qualcomm Ethernet PHYs**, unrelated.
- `AR803X` — Artosyn's newer **RISC‑V 150 MHz–7 GHz** SoC; a different product.
- `AR8001` — the *baseband* DSP that partnered AR8003 in DJI-era Lightbridge;
  the V1's baseband is integrated in the AR9201.

**[I] Naming note: AR8211 is an SoC sibling, not the V1 RF part.** Public
sources (Mads Tech wiki, sUAS News) write the Avatar chipset as
"AR9201/AR8211" and describe the newer AR8211 as having "H265 and 4K30
capabilities" - an application-processor/video-codec feature set, not an RF
transceiver. No extracted Avatar firmware (V1 ground, X, Sky, Lite, Mini, SE,
old, alpha) contains an `AR8211` string; every one identifies `AR9201`
(DTB `artosyn,sirius-9201-smart-usbcam`) and names `AR8003`/`AR8003S` for the
radio. Treat AR8211 as a sibling SoC variant (or package marking) unless a
board photo or datasheet proves otherwise; it is not the V1's RF front end.

**[C] The two AR8003 variants are two MIMO chains, not two bands.**
`rf8003_init` and `rf8003s_init` both program the baseband chip-select register
`0x606800c0` (`bic/orr` on bits `0x80000`/`0xc0000`), and the firmware logs
`chip_type …, chip1 mode_val:%2x, chip2 mode_val:%2x`. `close_second_rf8003s`
disables the second chain. Both chains serve the configured band selected by
`rf_band` (`RF_2G`/`RF_5G`).

**[I] Frequency coverage is 2.4 GHz *and* 5.8 GHz** (not "2.4 GHz only"). The
vendor page describes AR8003 as a 2.4 GHz part for one application, but the V1
PHY config lists both bands and both are used:
- 2.4 GHz: 2312–2462 MHz (10/20/40 MHz tables).
- 5.8 GHz: 5180–5878 MHz (10/20/40 MHz tables).
**[C]** from `bb_factory_cfg.json` `bb_chan_config`. This is the concrete reason
not to trust the generic "2.4 GHz" blurb for this board.

**[I] RF front-end = commodity WiFi FEMs + the AR8003 transceiver.** Firmware
strings `fem8575`, `fem85337`, `HW_VERSION_V_1_2, fem8575`, `bb_ctrl_fem`,
`BB_fem_open/close`, `lna_pa_close_all/part`, `config_lna_bypass`, and the
per-power `…_fem_default` tables identify Skyworks-class **5 GHz (`8575`) and
2.4 GHz (`85337`) WLAN FEMs** (PA + LNA + T/R switch). So the RF chain is a
2.4/5 GHz linear front-end feeding the AR8003 — wideband enough for 802.11-class
signals, but the demodulator behind it is Artosyn's.

---

## 2. Actual PHY capabilities (confirmed from `bb_factory_cfg.json`)

| Parameter | Values | Source |
|---|---|---|
| Band | 2.4 GHz, 5.8 GHz | `rf_band` 0:RF_2G 1:RF_5G |
| Bandwidth | 1.25, 2.5, 5, 10, 20, 40 MHz | `slot_bw_t`, `br_bw_t` |
| Modulation | BPSK, QPSK, 16‑QAM, 64‑QAM, 256‑QAM | `br_qam_t` |
| Code rate | 1/2, 2/3 A/B, 3/4 A/B, 5/6 | `mcs_map_cfg_t` |
| FEC | **LDPC** (+ HARQ) | `ldpc_*`, `harq_*` |
| Interleave | modes 0–7, up to 48 symbols, 5 ms | `slot_ofdm_num_t`, `sys_mode_sel` |
| Guard interval | CP 1/16, 1/8, 1/4 | `slot_cp_len_t` |
| MIMO | TX1/TX2 × RX1/RX2/RX4 | `slot_tx_rx_mode_t` |
| Frame structures | "7.1", "12.7", "broadcast", "mod_d" | `sys_init_cfg_*` |

**This is a custom OFDM PHY, not 802.11.** It has Artosyn-specific frame
structures, interleavers, LDPC/HARQ and channel plans. 802.11 (WiFi/WFB‑NG) uses
312.5 kHz subcarrier spacing, its own preamble/L‑SIG/HE‑SIG, Viterbi/LDPC with
802.11 block sizes, and a different MAC — none of which this hardware demod
implements. **[C]** (config) + **[I]** (incompatibility).

---

## 3. Alternative digital video

### DJI O3/O4 — **[C] incompatible**
DJI's OcuSync 3/4 run on the **Leadcore‑IP P1/S1/S2** silicon (LTE‑derived SDR),
per teardown/community analysis (fpvwiki "The Digital FPV Revolution"). DJI's
*early* Lightbridge used Artosyn AR8001+AR8003, but DJI left Artosyn for
Leadcore for OcuSync. The two lineages are **explicitly not interoperable**.
Same 5.8 GHz band, different PHY, different sync/FEC, no shared protocol.

### RubyFPV — **[I/C] incompatible**
RubyFPV (Petru Soroaga) is an open-source digital FPV stack that runs over
**802.11 WiFi adapters** (e.g. AWUS036ACH = RTL8812AU) across 2.4/5.8 GHz. Its
PHY is 802.11, its MAC is its own. The V1 has no 802.11 demodulator (see §4), so
it cannot receive or decode it.

### OpenIPC / WFB‑NG — **[C] incompatible**
WFB‑NG transmits raw **802.11** frames via RTL8812AU/EU. The V1 kernel has **no
`mac80211`, no USB WiFi driver**, and the AR8003/baseband is not an 802.11
receiver. Incompatible at the PHY. (Separately, OpenIPC *on* the V1 would need a
USB RTL8812AU + a rebuilt kernel — a different project from receiving it with
the built-in radio.)

### Could custom A7 firmware implement an alternative PHY? — **No [I]**
The A7 firmware *configures* the hardware demod (bandwidth, ModCod, interleave,
CP, frame structure) but the OFDM demod + FEC + HARQ are **fixed hardware**
(`0x6068` block; `rx_slot_rdout_isr` at `0x8a0588dc` consumes already-demodulated
slot descriptors). There is no evidence the modem's waveform/preamble/sync is
software-defined on the V1 (the CEVA DSPs present in the SoC are used for camera
ISP/AI on variants that load `ceva*` images; the V1 has **no ceva partitions**).
So a custom firmware can build a new **MAC/protocol on top of the existing PHY**
(useful between two Artosyn radios) but **cannot make the radio an 802.11, LTE,
or other OFDM receiver**.

---

## 4. Radio emulation / test modes

**[C] The firmware exposes extensive diagnostic control**, via the A7 CLI
(`analysis/baseband-cli.md`, 46 commands): `read_rf_reg`/`write_rf_reg` (full
128-register SPI access to both RF chips), `read_bb_reg`/`write_bb_reg`
(memory-mapped `0x6068`), `rf_cali`, `gain_ctrl`, `lna_bypass`/`config_lna_bypass`,
`bb_ctrl_fem`, `phy_irq_debug`, `phy_fs_result_debug`, `state_debug`,
`sram_dump`, `auxiliary_test`, `log_switch`, `stats`, `cfg`, `chan`,
`get_user_rcv_pkt_power`, `get_user_snr`, `get_user_ldpc_err_rate`,
`enable_ldpc_err_show`, `bb_fs_restart` (sweep), `close_second_rf8003s`.

**[C] The receive data path produces demodulated slots, not samples.**
`rx_slot_rdout_isr` reads status `0x60680000`, a descriptor pointer at
`0x606804e4` (→ `0x30140000` LDPC buffer when receiving), and popcounts a
per-entry bitmask. The DMA bases are `0x6068001c` (TX interleave),
`0x60680308` (RX de-interleave, `0x30170000`), `0x60680340` (LDPC/HARQ,
`0x30140000`). `bb_dump` saves the decoded payload to `/tmp/ap_sub_sink_data`,
not IQ.

**[C] `/dev/mem` reaches `0x6068xxxx` from Linux.** A register dump with a VTX
linked shows the descriptor/energy pages changing; a fast-read shows the
`0x60680500` page is energy/AGC/channel-estimate (updates at AGC cadence, not
sample rate). No register or DMA points at an ADC/time-domain sample buffer.

**[S] An undocumented AR8003 test/raw mode cannot be ruled out *from static
analysis*** — the datasheet is not public and the 128-register init tables are
opaque without it. But no firmware path, no register, and no DMA supports one.
Settling this needs bench probing of `read_rf_reg`/`write_rf_reg` and
`0x6068` test bits, watching for sample-rate activity.

---

## 5. Analog reception

**Not possible through the existing RF path. [I]**

- The RF front end (AR8003 + WiFi FEM) *does* downconvert RF to baseband — so
  "there is a receiver" is true — but the baseband **digitises and
  hardware-demodulates OFDM**. There is no exposed IF, no ADC output, and no
  analog FM discriminator/detector. **[C]** (no raw-sample path) + **[I]**.
- The FEM has PA/LNA/T/R-switch control (`bb_ctrl_fem`, `lna_bypass`,
  `lna_pa_close_*`) but no analog video output; the AR8003 datasheet is not
  public and nothing in the firmware references an analog demod path.
- RSSI/AGC/SNR are available only as **scalars** (`get_user_rcv_pkt_power`,
  `get_user_snr`, `gain_ctrl`), i.e. you can *detect* an analog VTX's energy but
  not recover its video.
- Correct distinction: an absent CVBS *decoder* is not the same as an absent RF
  *demodulator*. Here both are true — the SoC has no CVBS/video-ADC input (V1 DTB
  has only `ar_camera`; no `MS1858E`/`LT8668`), **and** the RF demodulator is a
  digital OFDM engine, not an analog FM detector. So analog video lacks both a
  demodulator output and a decoder.

A true analog receiver would require either an accessible IF/ADC (none) or an
external analog RX module feeding a video decoder — i.e. hardware.

---

## 6. Evidence / confidence summary

| Claim | Tag | Basis |
|---|---|---|
| SoC = AR9201, A7 Linux + A7 RTOS + CEVA | C | DTB, `a7_rtos`, boot log |
| RF = AR8003 + AR8003S, 2 chains, SPI | C | symbol names, `0x606800c0`, logs |
| 2.4 **and** 5.8 GHz, 1.25–40 MHz, BPSK–256QAM, LDPC/HARQ, TX2/RX4 | C | `bb_factory_cfg.json` |
| Custom OFDM, not 802.11 | C/I | PHY tables + no WiFi stack |
| Front-end = WiFi FEMs (8575/85337) | I | firmware strings |
| DJI O3/O4 = Leadcore, not Artosyn, incompatible | C | community teardown |
| RubyFPV / OpenIPC = 802.11, incompatible | C/I | project docs + no 802.11 stack |
| No raw IQ/ADC path in stock firmware | C | register dump, ISR, DMA |
| Hardware raw/test mode | S | unknown without AR8003 datasheet |
| Custom A7 cannot change PHY | I | hardware demod evidence |
| Analog FM impossible via stock path | I | no IF/ADC/discriminator |
| CEVA DSPs could host a new PHY | S | not loaded on V1; toolchain-gated |

Assumptions that could invalidate conclusions:
- That the AR8003 has no undocumented analog/test mode (unproven; datasheet not
  public).
- That the `0x6068` modem really is fixed-function (strong from register/DMA
  evidence, but not vendor-confirmed).
- That the CEVA DSPs are not used for the PHY on the V1 (no `ceva` partitions;
  could differ on other variants).

## 7. Experiments that would actually settle the open questions

1. **AR8003 die identification**: FCC filings / teardown / distributor datasheet
   for AR8003 and AR8003S → frequency range, modulation, any analog/test mode.
2. **RF register probing**: `read_rf_reg`/`write_rf_reg` across all 128 registers
   of both chips, before/after RX, looking for an IF/ADC/test enable; watch for a
   register that changes at sample rate.
3. **Baseband test-mode probing**: `write_bb_reg` to candidate bits in the
   `0x60680500`/`0x60681000` pages while watching DMA bases for a new
   sample-rate buffer (bench, reversible).
4. **CEVA inventory**: dump/verify whether any `ceva0..3` images exist on other
   variants and whether they touch the PHY — only relevant if the AR8003 path is
   ever bypassed.