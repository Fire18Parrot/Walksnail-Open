# AR8030 sample tap (AnalogAscention) vs AR9201 — 2026-12-19

Sources (read 2026-12-19):
- abdukir/AnalogAscention @ bcb07a7f (docs/HARDWARE.md, docs/ARCHITECTURE.md, firmware/*.patch)
- gehee/Open8030 @ 82d80182 (src/rf_device.c)
- fpvOS (gehee/fpvOS) ships both as Buildroot packages `analogascention` and `analogascention-radio`.
  This is what "fpvOS has raw I/Q" refers to: on-chip I/Q on the **AR8030**, through patched radio firmware.

## How the AR8030 tap works
- The BB block is **4 KiB** at 0x0a110000 (16 pages of 256 bytes).
- Tap A = BB+0xe78, low 16 bits. Tap B = BB+0xe74, high 16 bits (needs a 32-bit read).
  Each tap is 8-bit I (low byte) and 8-bit Q (high byte), and holds only the newest sample, post-resampler.
- The tap needs no enable write. It is live while the receive step runs. They replace the frame program with one
  long measurement (sweep) step, so the tap never freezes. Filter code BB+0x9f8[10:8]:
  3 = ±5 MHz at 11.2 MS/s, 4 = ±8.85 MHz at 22.4 MS/s, 5 = 44.8 MS/s.
- Read paths: the radio CPU at 8.7 M reads/s, or the AHB DMA at 16.2 M reads/s (limited by the bus bridge).
  The samples go to the RK3568 host over USB.
- Page 0xe is a read-only status page:
  - e30/e34: gain per chain
  - e6c: command
  - e70: power
  - e74/e78: taps
  - e90: counter
  - ea0+/ee0/ef0: SNR
- The 0x800–0xfff half also holds the frame engine:
  - 0x800/0x808/0x80c: control and reset
  - 0x9a0+: receive users
  - 0x9f8: analog step receive word
  - 0xb00, 0xf00

## Why it does not carry over to the AR9201
- The AR9201 BB window is **2 KiB**: 0x60680800–0x60680fff mirrors 0x000–0x7ff, and 0x60681000+ is the SPI master.
  The AR8030's whole upper half, page 0xe included, has no counterpart at the same offsets.
- The AR9201 packs its own equivalents into the 2 KiB with a different layout:
  - receive users at 0x150–0x180
  - gain words at 0x408–0x410 (four chains)
  - energy word at 0x528 (the counterpart of e70)
  There is no fixed offset between the two maps.
- The AR8030 tap needs no enable, so a live AR9201 tap would show up in any scan taken during receive.
  The earlier `tapscan` did exactly that: all 512 words, 9 600 passes, during a sweep stretched to 2.6 ms.
  Only the gain words changed. No register in the AR9201 window behaves like the tap.
- The RTOS image has only two literal BB references (0x60680000 and 0x60680300) and nothing above 0x7ff.

Verdict: the AR8030 tap is chip-specific. It does not exist in the AR9201's BB window, so AnalogAscention's
method cannot be ported to the goggles as is.
Still worth taking from it for any AR9201 sample path: the DSP chain (`engine/ardsp.c`, `aaf.c`) and the
decoder interface.
