# rtos-sdk: C patches for the V1 goggle A7 RTOS

Write new or replacement RTOS code in C. It is compiled against the firmware's own
functions at their real addresses and placed in the unused cave of the RTOS text. Two ways in:

- **Live (no reboot):** the patch adds commands to the RTOS shell and is written into the
  *running* RTOS from Linux through the stock `rtcmd` tool. Run its commands with
  `rtcmd <name> [args]`; read their output with `ar_logcat`.
- **Boot-time:** hooks (`CALL_BEFORE`/`REPLACE`) are wired into an OTRA image for the one-shot
  SD boot path (`analysis/goggles-session-runbook.md` §F): one boot, stock again on the next
  power cycle.

Either way a mistake only affects the RTOS in RAM; a power cycle restores stock.

The firmware is FreeRTOS V9.0.0 (GCC, `portable/GCC/ARM_CA7`) with a CMSIS-RTOS2 layer,
running in the ARM secure world on its own Cortex-A7. Its payload is at
`0x8a000000 + offset` (code from `0x8a000800`).

## Quick start

```sh
make EX=peek live              # build/peek.live.sh (live patch)
make EX=bbhold                 # build/bbhold.img (boot-time patch)
make EX=<ex> test              # emulator test of either kind, no hardware needed
```
`PY=` selects a Python with `unicorn` and `capstone`.

Live: copy `build/<ex>.live.sh` to the goggles and run it (it takes a few seconds per KiB).
In a second shell, `ar_logcat` shows the RTOS log. Then `rtcmd sdk_ping` etc.
Boot-time: copy `build/<ex>.img` to the SD card as `rtos-test/once.img` and power-cycle.

## Live patches

The RTOS runs a FreeRTOS+CLI shell (84 commands; list in `work/rtos-re/cli_commands.json`).
It registers an `rpc_fs` device `remote_cmd`: a write runs one command line
(`cmd_write` `0x8a018294`). Linux's `rpc_fs.ko` exposes it as `/dev/remote_cmd`, and the stock
`/usr/bin/rtcmd` writes its arguments there. Command output goes to the RTOS log ring
(`log_output`, 4096 lines of 256 B), which `ar_logcat` reads (the device's ioctl `0xf` returns
the ring's address).

`build/<ex>.live.sh` (from `tools/rtosload.py`) only uses stock shell commands. The RTOS
text is mapped read-only and its data execute-never (L1 table at `0x8a4f0000`), so a live patch
gets its own window:
1. One `wr_reg` adds an L1 section entry mapping the unused VA `0x88700000` to the unused,
   RTOS-reserved PA `0x8e700000` read-write-executable. That entry was a fault entry, so no
   stale TLB entry exists. Live patches are linked there (`ld/live.ld`; code, data and bss in
   one MiB).
2. `wr_reg ADDR VALUE` writes each word through the RTOS's identity data mapping of the PA
   (`strtoul`, so full 32-bit values work).
3. The handler slot of the debug command `phy_irq_debug` (definition `0x8a465748`, RAM) is
   pointed at the firmware's `dcache_clean_all` (`0x8a1ba17c`) and then
   `icache_bp_inv_all_is` (`0x8a1ba310`), running the command after each.
4. The slot is pointed at `sdk_live_init` and run once. It unlinks commands of any earlier
   live patch (heap definitions whose handler is in the window; never static ones like the
   bootstrap slot), then registers a heap copy of each `CLI_COMMAND` (the shell keeps the
   pointer). The slot is restored.

Guards (needs `memtool` next to the script): md5 of the image-length prefix of
`/dev/mtdblock19` (the partition is padded), the stock `phy_irq_debug` definition, the window's
L1 entry (empty, or ours on a reload), and an "RTOS still answers" check before and after the
risky steps. `rtcmd` never reports a failure itself: a dead RTOS just stops logging.
Live patches cannot use `CALL_BEFORE`/`REPLACE` (that would mean rewriting running code);
`rtosload.py` refuses them.

```c
static int hello(char *out, size_t len, const char *cmdline) {
  log_printf(3, "hello, arg 1 = %x\n", cli_u32(cmdline, 1, 0));
  return 0;
}
CLI_COMMAND("sdk_hello", "sdk_hello N: say hello", hello);
```
Handlers run in the RTOS's `rpc_fs` task. `cli_arg()`/`cli_u32()` parse the command line.

## Pieces

| Path | What |
|---|---|
| `include/rtos.h` | firmware API (CMSIS timers, malloc, log, BB/RF access), hook macros, IRQ/cache/counter helpers |
| `include/bb.h` | baseband/SPI/packet-buffer addresses that are understood |
| `ld/symbols.ld` | `PROVIDE(name = addr)` for ~2270 recovered firmware functions (`tools/gensyms.py`) |
| `ld/rtos.ld` | code/rodata in the cave `0x8a380000–0x8a3fefff`; `.data`/`.bss` at `0x8e700000` (RTOS-reserved DDR) |
| `ld/sdk_runtime.c` | copies `.data` / zeroes `.bss` once per boot (or live load); every trampoline calls it |
| `ld/sdk_live.c` | `sdk_live_init`: registers the patch's `CLI_COMMAND`s after a live load |
| `tools/rtospatch.py` | boot-time: places the ELF, builds trampolines at `0x8a3ff000+`, patches hook sites, repacks with a correct checksum |
| `tools/rtosload.py` | live: generates the goggles-side `rtcmd` load script |
| `tools/emu.py` | unicorn harness with firmware services stubbed; runs `examples/<ex>.test.py` (`--live` for live patches) |
| `tools/obs_report.py` | prints an `sdk_obs` record dumped with `memtool` |
| `examples/peek.c` | smallest live patch: `sdk_ping`, `sdk_peek ADDR [N]` |
| `examples/stepobs.c` | live `sdk_obs`: held, fenced baseband experiments (frame program, bit flips) |
| `examples/bbhold.c` | boot-time: the 2026-12-09 held-receive probe, rewritten in C |
| `examples/rxcp.c` | boot-time: `REPLACE` of `bb_set_rx_cp` |

## Hooks

- `CALL_BEFORE(addr, fn)`: `fn(struct sdk_regs *)` runs before the instruction at `addr`, with
  r0–r12, lr and the flags saved (and writable through the struct). The displaced instruction
  is moved into the trampoline. Branches are re-targeted; anything else that reads `pc` is
  refused, so hook one instruction later.
- `REPLACE(addr, fn)`: the firmware function at `addr` jumps to `fn` (same AAPCS arguments and
  return). The first two instructions of the original are overwritten.

## Rules

- Integer code only (`-mgeneral-regs-only`): FreeRTOS tasks do not all own an FPU context.
- Keep writable state in `.data`/`.bss` or `SDK_OUT`, not in the cave (it is writable, but
  `.data` is what `sdk_runtime_init` resets per build).
- Keep IRQ-masked sections short (tens of ms has been fine).
- `SDK_OUT` (`0x8e800000`) is readable from Linux with `work/rtos-exp/memtool`; call
  `dcache_clean()` on what you write there.
- `rtcmd` itself is stock: `rtcmd read_reg ADDR`, `rtcmd wr_reg ADDR VAL`, `rtcmd read_bb_reg`,
  `rtcmd read_rf_reg`, `rtcmd hwbp ...` (hardware breakpoints) work without any patch.
- Built images contain vendor code: never publish them (`*.img` is gitignored).
