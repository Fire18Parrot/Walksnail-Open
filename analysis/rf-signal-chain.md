# V1 RF / baseband signal chain (reverse-engineering state)

Scope: what the V1 firmware reveals about its RF and baseband path, and what a
future analog or custom receive feature would need. Confirmed findings are
separated from inferences.

## Confirmed: two SPI-connected RF chips

`analysis/baseband-cli.md` documents the RTOS commands that touch RF registers:

- `write_rf_reg <chip> <reg> <value>`: `chip == 0` selects SPI device 5, any
  other chip value selects SPI device 7. Register is 7-bit (`<= 0x7f`), data is
  8-bit.
- `read_rf_reg [reg]`: reads a register from both SPI 5 and SPI 7; with no
  argument it dumps registers `0..0x7f` from SPI device 5.

The RTOS image names two RF device families:

| Function (approx) | Name |
|---|---|
| `0x8a07df54` | `rf8003_init` |
| `0x8a096364` | `rf8003s_init` |
| `0x8a082f98` | `RF8003s_getCfgData`, `RF8003s_CalcSweepRegTable` |
| `0x8a0830ec` | `RF8003xCalcRegister2Frq` |
| `0x8a0856e0` | `RF8003s_rc_selection` |
| `0x8a07f9b4` | `HAL_BB_SpiDataTransInit`, `HAL_BB_SpiData_UART_Init` |

`work/gnd_extracted/.../bb_factory_cfg.json` inside the `userapp` tree contains
`rf8003s_init_reg` and `rf8003_init_reg` 128-byte register tables plus
`rf_chip`, channel tables and OFDM/MCS parameters. The two chips are initialized
separately and the second one can be closed (`close_second_rf8003s`).

**Inference:** the V1 uses one AR8003/RF8003-family transceiver per antenna for
diversity and/or a second band. This is separate from the AR8030, which is a
discrete USB radio chip used by fpvOS/Open8030 on other hardware, not an
AR9201-integrated block.

**Confirmed externally (vendor/community):** the `AR8003` is a dedicated
**2.4 GHz digital RF transceiver ASIC** designed by Artosyn (CoolChip/KuXin) to
work with the `AR8001` baseband for the drone FPV image-transmission system:
"optimized **OFDM** modulation", "adaptive frequency hopping", and the same
family DJI used in the Spark/Lightbridge. `AR8003S` is the upgraded variant.
There is **no analog/FM mode** — it is a digital OFDM transceiver by design, and
the full datasheet is not public. So the V1's RF is digital end-to-end; analog
reception is not a firmware omission but absent from the silicon.

## Confirmed: baseband register space

The baseband block is memory-mapped at `0x60680000` with pages `0x100` apart,
page 0 through page 5. `read_bb_reg`/`write_bb_reg` address one byte inside a
32-bit register:

```text
address = 0x60680000 + page*0x100 + reg
```

The baseband init routine at `0x8a066d7c` allocates a `0x109820`-byte region and
programs three DMA descriptor registers:

| Register | Role (from buffer layout and adjacent code) |
|---|---|
| `0x6068001c` | transmit interleave buffer |
| `0x60680308` | receive de-interleave buffer |
| `0x60680340` | LDPC/HARQ buffer |

Each region is `0x800` bytes and is filled with `0xa5` during init. These are
coded-bit / symbol buffers for the OFDM link, not raw ADC samples.

## Confirmed: what the receive path produces

`rx_slot_rdout_isr` (`0x8a0588dc` region) consumes hardware-demodulated slot
descriptors: data pointer at `+0x40`, length at `+0x50`, a second buffer pointer
at `+0x54`, and a count at `+0x0c`, delivered over ICC queue IDs 5/7/1/0. The RTOS
pipeline then has elements such as
`ar_element_bb_dev_bm_video_sink_pad_buffer_chain` and
`ar_element_bb_ap_sub_sink_save_data_to_file`. This is a digital link: coded
OFDM slots in, decoded payload out.

Disassembly of the ISR (`work/a7_rtos.bin`, base `0x8a000000`) confirms the shape:

- reads status `0x60680000` and a **descriptor pointer** from `0x606804e4`;
- toggles an IRQ/ack bit at `0x60680344` (`orr #1` / `bic #1`);
- parses descriptor fields `[desc]`, `[desc+4]` (`#0x10`, `ubfx #0x18,#2`),
  `[desc+8]` (9-bit, `ubfx #0x10,#1`), then walks an array at `desc+0x10`;
- popcounts a per-entry bitmask (trailing-bit loop) — counting received
  slots/subcarriers, not samples.

No routine in this path copies raw ADC/IQ into a CPU buffer; it consumes
hardware-demodulated slot descriptors.

`bb_dump` does not change that. It only enables
`ar_element_bb_ap_sub_sink_save_data_to_file` (`0x8a0e3b54`), which writes
received payload to `/tmp/ap_sub_sink_data` after about `0x10000` bytes. That is
useful for protocol analysis of the digital stream, not a sample capture.

## Confirmed: no analog input block in the V1 DTB

The V1 DTB has no ADC/IIO video-input node, no external video decoder, and
`i2c1` is empty. The only ADC references in the firmware are SAR ADC channel 3
(power/thermal) and the audio codec ADC. The Goggles X analog input path
(`MS1858E` CVBS-to-HDMI plus `LT8668`/`LT8631` HDMI switches) is X-specific and
has no V1 equivalent in the available evidence.

**Conclusion:** the V1 does not ship an analog video decoder path in the stock
firmware, and the AR9201's baseband does not expose raw samples through any
documented or discovered API.

## Open question that decides any analog feature

Does the RF8003 front end plus AR9201 baseband have a test or raw path that can
place digitized samples in a CPU-readable buffer?

Evidence for "no":

- No `IQ`/raw-sample API string, only sweep/energy/RSSI and decoded slots.
- The `0x6068` DMA regions are sized and used as FEC/interleave/HARQ buffers.
- All CLI commands are register/diagnostic/dump-of-decoded-stream oriented.

Evidence for "possibly":

- `boot_assist` loads the RTOS with only a byte-sum checksum
  (`analysis/baseband-rtos.md`), so a custom RTOS can program `0x6068xxxx`
  registers directly. If the baseband has an undocumented ADC/DMA path, custom
  firmware could use it.
- The RF8003 PLL is software-programmed
  (`RF8003xCalcRegister2Frq`, `RF8003s_CalcSweepRegTable`), so arbitrary
  frequencies and sweep tables are reachable.
- `BB_SweepSkyEnergy`, `sky_startSweep`, `sky_SweepProcess` and
  `sky_auto_adjust_agc_gain` prove there is a digitized receive-power path at
  least at channel granularity.

This cannot be settled by static analysis alone. It requires either hardware
documentation for the AR9201/RF8003 or bench experiments with the register
access commands.

### Empirical probe on hardware (answered: no raw path found)

The baseband register block is **readable from Linux via `/dev/mem`** (`devmem`)
on the V1 — it is not firewalled to the RTOS. Dumping `0x60680000..0x606805ff`
and `0x60681000..0x606810ff`, VTX off vs on vs repeated, shows:

| Region | Behaviour | Meaning |
|---|---|---|
| `0x60680400` page | fills with slot metadata only when a VTX is linked; `0x606804e4` = `0x30140000` then, `0` otherwise | RX slot-descriptor path (the ISR's pointer) → LDPC/HARQ buffer |
| `0x60680500` page | `0x60680520` cycles `0x6C1C/3D/5D/7D` (slow); `0x60680528`, `0x60680560..9c` change every read | PHY energy / AGC / channel-estimate, not a sample stream |
| DMA bases | `0x6068001c=0x82000000` (TX interleave), `0x60680308=0x30170000` (RX de-interleave), `0x60680340=0x30140000` (LDPC/HARQ) | FEC buffers only |
| `0x60681008` | `0` | nothing |

No register or DMA points at an ADC/time-domain sample buffer; the "live"
registers update at energy/AGC cadence, not sample rate. **Conclusion: the
V1 baseband exposes only the demodulated digital link; there is no raw-sample
path to drive as an SDR.** (Positive side effect: `/dev/mem` can read/monitor
the baseband block from a plugin — useful for energy/AGC/tuning, just not SDR.)

Reproduce with `tools/bbdump.sh` (dump) and `devmem` (fast reads).

## Realistic path if raw access is unavailable

If the baseband only ever produces demodulated slots, an analog FM video feature
on V1 would require external hardware: an analog 5.8 GHz receiver module feeding
a video decoder (or a direct CVBS path) into the SoC. The stock firmware has no
driver for that, so the feature would be a new userspace pipeline plus a device
tree/driver addition, which is a much larger change than the current plugin
layer.

## AR8030 comparison

The AR8030 is a separate USB radio chip (`4152:8030` bootloader, `1d6b:8030`
high-speed mode) used by fpvOS/Open8030 on Caddx Ascent VRX Pro (RK3568). Its
stock baseband is proprietary and Open8030 is the open replacement; `bb_config`
JSON selects radio configuration. The AR8030 abstraction (radio firmware + USB
+ `arlink`/`bb_config`) is a useful architectural reference, but the AR8030
transport is USB and its RF block is not the AR9201's SPI RF8003 pair. Portable
lessons are limited to the separation of radio firmware from the host and the
use of a JSON radio configuration; the register-level work is not portable.

## Next RF steps

1. Finish the Linux <-> RTOS interface map (`analysis/baseband-interface.md`) so
   channel/config commands can be driven from Linux and their effects measured.
2. Use `read_bb_reg`/`write_bb_reg` on hardware to characterize each
   `0x6068xxxx` page, starting with the DMA/completion registers around
   `0x6068001c` and the `0x60681008`–`0x60681060` block.
3. Look for a baseband test mode by static analysis of `auxiliary_test`,
   `sram_dump`, `phy_irq_debug` and the ISR registrations in
   `analysis/a7_rtos-idents.tsv`.
4. Only then decide between a custom-RTOS experiment and an external receiver
   design.
