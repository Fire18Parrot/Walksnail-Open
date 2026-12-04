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
