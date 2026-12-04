# A7 RTOS baseband CLI surface

Source: `work/a7_rtos.bin` (raw ARM, linked at `0x8a000000`). The command table
is at file offset `0x465400`, 46 entries of `0x18` bytes. Linux reaches these
commands through the serial/ICC command path (`ar_bb_cmd_msg_router_thread`).
Handler addresses are VAs.

| # | Command | Help | Handler | args |
|---:|---|---|---:|---:|
| 0 | `bb_recfg_cmd` | `bb_recfg_cmd slot_bw` | `0x8a04f118` | 1 |
| 1 | `bb_dump` | `open bb dump, get data file in linux:/tmp` | `0x8a04c6ec` | 0 |
| 2 | `ring_buf_debug` | `open / close ring-buf log` | `0x8a04d570` | 0 |
| 3 | `br_data_snd` | `br_data_snd` | `0x8a04d588` | 0 |
| 4 | `broadcast_qam_mode_cmd` | `broadcast_qam_mode_cfg 0:mcs2  1:mcs3rep2` | `0x8a04f1e8` | 2 |
| 5 | `close_second_rf8003s` | `close second rf8003s` | `0x8a04d5ec` | 0 |
| 6 | `test_bb_lock_time_cost` | `bb lock time auto test` | `0x8a04f2c0` | 0 |
| 7 | `set_ap_work_mode` | `set_ap_work_mode_cmd 0:MODE_MASTER  1:MODE_SLAVE` | `0x8a04f71c` | 1 |
| 8 | `set_bb_dist_st` | `set bb dist state (0-in ,1 out)` | `0x8a04f378` | 1 |
| 9 | `get_cur_bb_distance` | `get cur bb distance (m)` | `0x8a04d614` | 0 |
| 10 | `get_cur_bb_status` | `get cur bb status` | `0x8a04d644` | 0 |
| 11 | `reset_bb_to_null` | `reset bb to null state` | `0x8a04f334` | 0 |
| 12 | `bb_fs_restart` | `bb_fs_restart chn_num chn_table [example bb_fs_start 3 20 30 40, meaning sweep 5000+10*20, 5000+10*30 ....]` | `0x8a04d430` | 6 |
| 13 | `set_bb_pair_id` | `set_bb_pair_id uint32_t addr` | `0x8a04f7c4` | 1 |
| 14 | `set_bb_lock_dbg_flag` | `set_bb_lock_dbg_flag_cmd 0 disable, 1 enable` | `0x8a04d33c` | 1 |
| 15 | `enable_ldpc_err_show` | `enable_ldpc_err_show 0 disable, 1 enable, only valid in debug_mode` | `0x8a04ef14` | 1 |
| 16 | `config_lna_bypass` | `config_lna_bypass 0-1. 0 bypass, 1 enable` | `0x8a04f3e8` | 1 |
| 17 | `get_user_rcv_pkt_power` | `get_user_rcv_pkt_power` | `0x8a04f4e8` | 0 |
| 18 | `get_user_ldpc_err_rate` | `get_user_ldpc_err_rate` | `0x8a04d73c` | 0 |
| 19 | `get_user_snr` | `get_user_snr` | `0x8a04d7b0` | 0 |
| 20 | `bb_ctrl_fem` | `bb_ctrl_fem` | `0x8a04f548` | 1 |
| 21 | `get_mcs_value` | `get_mcs_value` | `0x8a04d7ec` | 0 |
| 22 | `set_mcs_value` | `set_mcs_value value, range is 0-5` | `0x8a04d85c` | 1 |
| 23 | `set_mcs_mode` | `set_mcs_mode mode, 0 is auto, 1 is manual` | `0x8a04f5d4` | 1 |
| 24 | `gain_ctrl` | `gain_ctrl` | `0x8a04ecb0` | 0 |
| 25 | `ldpc_ctrl` | `ldpc_ctrl` | `0x8a04ecf4` | 0 |
| 26 | `format_status` | `format_status` | `0x8a04ed38` | 0 |
| 27 | `sram_dump` | `sram_dump` | `0x8a04ed7c` | 0 |
| 28 | `log_switch` | `log_switch open or close log print, one bit one flag; 0:bb dt log` | `0x8a04d998` | 1 |
| 29 | `stop_bb` | `stop_bb` | `0x8a04d968` | 0 |
| 30 | `start_bb` | `start_bb` | `0x8a04d980` | 0 |
| 31 | `state_debug` | `state_debug` | `0x8a04edc0` | 0 |
| 32 | `ce_crt_debug` | `ce_crt_debug` | `0x8a04ee04` | 0 |
| 33 | `br_pkt_debug` | `br_pkt_debug` | `0x8a04ee48` | 0 |
| 34 | `bb_slave_debug` | `bb_slave_debug` | `0x8a04ee8c` | 0 |
| 35 | `phy_irq_debug` | `phy_irq_debug` | `0x8a04efe4` | 0xff |
| 36 | `rf_cali` | `rf_cali` | `0x8a04f690` | 1 |
| 37 | `phy_fs_result_debug` | `phy_fs_result_debug` | `0x8a04eed0` | 0 |
| 38 | `write_rf_reg` | `write_rf_reg chip reg value` | `0x8a04dcf4` | 3 |
| 39 | `read_rf_reg` | `read_rf_reg reg_index` | `0x8a04de0c` | 1 |
| 40 | `write_bb_reg` | `write_bb_reg page_index reg_index value` | `0x8a04c768` | 3 |
| 41 | `read_bb_reg` | `read_bb_reg page_index reg_index` | `0x8a04c874` | 2 |
| 42 | `auxiliary_test` | `auxiliary_test 1:open 0:close` | `0x8a04df5c` | 1 |
| 43 | `stats` | `stats info` | `0x8a04e060` | 0xff |
| 44 | `cfg` | `cfg info` | `0x8a04e340` | 0xff |
| 45 | `chan` | `chan info` | `0x8a04e66c` | 0xff |

The `args` column is the encoded argument count; `0xff` marks a variadic handler.

## Register access commands

These are the only commands that directly touch RF/BB registers. They are useful
for controlled experiments and are the closest thing to a hardware probe
surface, but they are **not** a sample/IQ interface.

### `write_rf_reg <chip> <reg> <value>` (`0x8a04dcf4`)

- Rejects a value above `0xff` or a register above `0x7f`.
- `chip == 0` selects SPI device **5**; any other chip value selects SPI device
  **7**.
- Calls the SPI write wrapper at `0x8a07e7d8(device, reg, value)`.
- This confirms a 7-bit register address and 8-bit data, with two RF chips.

### `read_rf_reg [reg]` (`0x8a04de0c`)

- With a register argument, reads both SPI 5 and SPI 7 through `0x8a07e790` and
  prints both bytes.
- Without an argument it dumps registers `0..0x7f` of SPI device 5, printing a
  line per register and a separator every 16 registers.

### `write_bb_reg <page> <reg> <value>` (`0x8a04c768`)

- Accepts `page <= 5` and `reg <= 0xff`.
- Address is a byte lane of a 32-bit register:
  `0x60680000 + page*0x100 + reg`, with byte lane `(reg & 3) * 8`.
- So page 0 covers `0x60680000`–`0x606800ff`, page 5 covers
  `0x60680500`–`0x606805ff`.

### `read_bb_reg <page> <reg>` (`0x8a04c874`)

- `page <= 5`.
- `reg <= 0xff`: prints the single byte at
  `0x60680000 + page*0x100 + reg`.
- `reg > 0xff`: prints the whole 0x100-byte page as 32-bit words with four
  fields per word.

## What `bb_dump` actually saves

`bb_dump` (`0x8a04c6ec`) only sets the global byte at `0x8a4ac258` to `1`. That
flag is consumed in `ar_element_bb_ap_sub_sink_save_data_to_file`
(function `0x8a0e3b54`), which writes received stream data to
**`/tmp/ap_sub_sink_data`** once about `0x10000` bytes accumulate.

This is a downstream *demodulated and decoded stream* dump, not raw ADC/IQ. It is
still useful for protocol analysis of the digital link, but it does not expose RF
samples.

Related sinks and paths exist for display and audio, e.g.
`/tmp/display_dump.bin` (`ar_display_save_data_to_file`) and
`/tmp/i2s_sink.pcm`.

## Other notable debug commands

- `sram_dump` (`0x8a04ed7c`) toggles byte `0x8a4ac2e6` (base
  `0x8a4ac258 + 0x8e`) and prints enabled/disabled.
- `auxiliary_test` (`0x8a04df5c`) lazily creates a task at `0x8a04c758`
  (`r0+0xe4` callback, created via `0x8a1b0410`) and starts/stops it with the
  argument; the handle lives at `0x8a4ac258 + 0xe0 = 0x8a4ac338`.
- `phy_irq_debug`, `phy_fs_result_debug`, `state_debug`, `gain_ctrl`,
  `ldpc_ctrl`, `format_status`, `stats`, `cfg`, `chan` are diagnostic print
  handlers around the `0x8a04e0xx`–`0x8a04f0xx` region.
- `rf_cali` (`0x8a04f690`) is an RF calibration trigger with one argument.

## Relevance to a future feature

For any analog or new receive feature we must first answer whether the RF8003
front end and baseband expose a sample stream that the RTOS can route somewhere.
Nothing in the CLI surface does that today. The commands above let us:

1. read/write RF and baseband registers safely from the running system,
2. force channel/sweep and diagnostics,
3. capture the decoded digital stream for protocol work,
4. toggle the debug dump and calibrations.

They do not provide raw samples. Establishing whether raw samples exist requires
disassembling the PHY/BB data path (`rx_slot_rdout_isr`, the `0x6068001c` /
`0x60680308` / `0x60680340` DMA bases, and the `0x60681008`–`0x60681060` block)
and then experimenting on hardware. That is the next RF reverse-engineering step.
