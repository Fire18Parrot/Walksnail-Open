# rtos-sdk: C patches for the V1 goggle A7 RTOS

Write new or replacement RTOS code in C. It is compiled against the firmware's own
functions at their real addresses, placed in the unused cave of the RTOS text, and wired
in with hooks. The result is a normal OTRA image for the one-shot SD boot path
(`analysis/goggles-session-runbook.md` §F): one boot, stock again on the next power cycle.

The firmware is FreeRTOS V9.0.0 (GCC, `portable/GCC/ARM_CA7`) with a CMSIS-RTOS2 layer,
running in the ARM secure world on its own Cortex-A7. Its payload is at
`0x8a000000 + offset` (code from `0x8a000800`).

## Quick start

```sh
make EX=bbhold                 # build/bbhold.img
make EX=bbhold test            # emulator test, no hardware needed (needs unicorn + capstone)
```
`PY=` selects a Python with `unicorn` and `capstone` (tools/rtospatch.py needs capstone).
Copy `build/<ex>.img` to the goggle SD card as `rtos-test/once.img` and power-cycle.

## Pieces

| Path | What |
|---|---|
| `include/rtos.h` | firmware API (CMSIS timers, malloc, log, BB/RF access), hook macros, IRQ/cache/counter helpers |
| `include/bb.h` | baseband/SPI/packet-buffer addresses that are understood |
| `ld/symbols.ld` | `PROVIDE(name = addr)` for ~2100 recovered firmware functions (`tools/gensyms.py`) |
| `ld/rtos.ld` | code/rodata in the cave `0x8a380000–0x8a3fefff`; `.data`/`.bss` at `0x8e700000` (RTOS-reserved DDR) |
| `ld/sdk_runtime.c` | copies `.data` / zeroes `.bss` once per boot; every trampoline calls it |
| `tools/rtospatch.py` | places the ELF, builds trampolines at `0x8a3ff000+`, patches hook sites, repacks with a correct checksum |
| `tools/emu.py` | unicorn harness with firmware services stubbed; runs `examples/<ex>.test.py` |
| `examples/bbhold.c` | the 2026-12-09 held-receive probe, rewritten in C |

## Hooks

- `CALL_BEFORE(addr, fn)`: `fn(struct sdk_regs *)` runs before the instruction at `addr`, with
  r0–r12, lr and the flags saved (and writable through the struct). The displaced instruction
  is moved into the trampoline. Branches are re-targeted; anything else that reads `pc` is
  refused, so hook one instruction later.
- `REPLACE(addr, fn)`: the firmware function at `addr` jumps to `fn` (same AAPCS arguments and
  return). The first two instructions of the original are overwritten.

## Rules

- Integer code only (`-mgeneral-regs-only`): FreeRTOS tasks do not all own an FPU context.
- The cave is read-only after the MMU is on. Writable state goes in `.data`/`.bss` or `SDK_OUT`.
- Keep IRQ-masked sections short (tens of ms has been fine).
- `SDK_OUT` (`0x8e800000`) is readable from Linux with `work/rtos-exp/memtool`.
- Built images contain vendor code: never publish them (`*.img` is gitignored).
