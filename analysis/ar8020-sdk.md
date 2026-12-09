# Artosyn AR8020 SDK (coolfly mirror): what it tells us

Source: public Gitee repo `flyiscool/Gnd` (commit `a98ac4ee`, 2020-02-22), the
ground-side firmware of "coolfly", an open-source PX4 flight controller on the
AR8020. Cloned read-only to `work/ref-ar8020/Gnd` (gitignored; untrusted,
never built or run). The headers say `Copyright: 2016-2020, Artosyn. Co.,
Ltd.`, so this is the genuine vendor SDK (`AR8020SDK_00.01.15`). The repo's
BSD licence covers only the coolfly author's code; **keep SDK content out of
anything published.** No public trace ties the account to Artosyn (酷芯微电子);
the org calls itself a project "based on artosyn AR8020".

Generation map: AR8001+AR8003 → **AR8020+AR8003S** → AR9201+AR8003S (ours).
Same RF chip as the goggles; different baseband.

## Answers

- **[C] No raw-I/Q / capture / ADC-dump API in the vendor SDK.** 1510 named
  symbols in `libAR8020drv.a` (cpu0-2) plus `libboard.a`; the headers
  `hal_bb.h`, `hal_bb_debug.h`, `bb_types.h`, `wireless_interface.h`. The only
  radio measurements are sweep energy/noise (`BB_GetSweepPower`,
  `BB_GetSweepNoise`, `sky_GetSweepResult`, `sweep_energy[21*8]` in
  `bb_types.h`), AGC (`BB_SetAgcGain`) and signal-quality stats.
  "Debug mode" (`HAL_BB_SetBoardDebugModeProxy`, `WIRELESS_INTERFACE_SWITCH_DEBUG_MODE`)
  and `ENTER_TEST_MODE` are link/MCS overrides, not sample taps. This agrees
  with every on-device result (`rtos-iq-hunt.md`, `ar8030-kinship.md` §11).
- **[C] Our RTOS is built from the same code base.** Shared names include
  `sky_startSweep`, `sky_SweepProcess`, `BB_SweepSkyEnergy`,
  `RF8003s_CalcSweepRegTable` (ours) / `RF8003s_CalcFrq2Register` (SDK),
  `EK_2t2r_sky_sweep_boardCfg`; 38 exact function/global names overlap with
  `a7_rtos-idents.tsv`.
- **[C] The AR8020 reaches its baseband over SPI** (`BB_SPI_ReadByte`,
  `BB_SPI_curPageWriteByte`, paged byte registers), unlike the AR9201's MMIO
  block at 0x60680000. Baseband register offsets will not transfer directly;
  function, struct and AR8003S knowledge will.

## Useful for later

- AR8003S driver with names (`libboard.a`): `RF_init`, `RF_CaliProcess`,
  `RF8003s_CalcFrq2Register`, `RF_RegValue2Frq`, `RF8003s_SPI_Read/WriteReg_internal`,
  `RF_8003s_regs0/1` (init tables), `pstru_rf{0,1}_reg{Before,After}Cali`.
  Disassembling these (Thumb-2, `.a` keeps names) would cross-check the PLL
  word format in `ar8030-kinship.md` §7 and label AR8003S registers.
- `Application/ConfigData/bbrf_board_ZZ_2t2r.c`: board RF/BB config with
  comments, e.g. RF reg `0x00=0x74` "1Tx only", BB `0x90/0x91` TX/RX chain
  enables, PA power table `10*lg10(x/64)` (13 dBm→0x4fc … 22 dBm→0x279f),
  sweep and band-switch parameters. Same `STRU_*` layouts as our
  `bb_factory_cfg.json` RF init tables.

## Related vendor document: Artosyn P301-D product brief (FCC 2A9XO-ARLINK-P301-D)

Copy: `work/refs/artosyn-P301-D-product-brief-v1.0.3.pdf` (Artosyn, V1.0.3).
A generic OEM data-link module on **AR9201 + AR8003S**, the goggles' exact chipset.

- TDD, OFDM, MIMO (2T2R TX / 1T2R RX), BPSK/QPSK/16QAM/64QAM, multiple code
  rates, automatic MCS; channel bandwidth **10/20/40 MHz**; max **60 Mbps**;
  2.3–2.7 GHz and 4.9–5.9 GHz; 1 AP to 1–4 DEV, point-to-multipoint.
- Latency: **"Wireless transmission latency 30ms"**,
  **"Video transmission latency 100ms@1080P60 (DVP input->DVP output)"**.
  This is the generic module; Walksnail's tuned pipeline does ~20 ms
  glass-to-glass on the same silicon, so the stock figures are not a floor.
- Sensitivity is specified per channel type, all **"repeat off"**: SLOT −101 dBm
  (BPSK 10M), BR −103 dBm (BPSK 5M). "BR" = the 5 MHz broadcast/control
  channel (matches the RTOS `br_*`/`slave_on_scan_br_*` functions). "Repeat"
  is evidently a switchable setting (repetition/retransmission), which bears on
  the retransmission-off idea.
- "The module can detect the controlling signal of ACK message transmitting
  from remote device and verify whether it shall resend or discontinue
  transmission": ACK-based resend at the link layer.
- Codecs: H.264 1080p60, H.265 4Kx2K@30 + 1080p@30, MJPEG. Interfaces:
  BT.1120/BT.656, RGB888, MIPI CSI-4, USB 3.0, GbE, CAN, UART.
- Pinout (CON1/CON2): no I/Q or RF-ADC pins; only general `SOCADC_IN1-4`, SPI,
  I2S, UARTs, DVP and MIPI. The EVB has a "Debug UART".
