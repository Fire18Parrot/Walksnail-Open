# research/: experiment code and small results from the analog / raw-I/Q investigation

This folder holds the code and small text results behind `analysis/rtos-iq-hunt.md`, copied out of the
local `work/` tree. The capture data (decoder-buffer snapshots, AGC captures, register logs, plots;
about 2 GB uncompressed) is too large for git and is published as a release asset:
**[research-data-2026-12](https://github.com/Fire18Parrot/Walksnail-Open/releases/tag/research-data-2026-12)**
(`walksnail-open-research-data-2026-12.tar.zst`; the USB-adapter I/Q captures are
`walksnail-open-dongle-iq-captures-2026-12.tar.zst`). Unpack it next to this folder; the paths inside match
`rtos-exp/` here (`tar --zstd -xf walksnail-open-research-data-2026-12.tar.zst`).

Nothing here is vendor firmware: the stock images, extracted trees, the RTOS decompile and patched RTOS
images stay local. Scripts written for one session may assume their data in the current directory.

| Path | What it is |
|---|---|
| `rtos-exp/memtool/` | `/dev/mem` peek/poke helper used on the goggles |
| `rtos-exp/probe/` | ARM assembly payloads hooked into the RTOS for in-RTOS reads (`bbhold`, `gapprobe`, `rfdump`, `rfdump2`) |
| `rtos-exp/memprobe/` | physical address-space sweep (`memprobe.c`, `sweep*.sh`, `gwatch.sh` ping watchdog); `sweep.hangs` lists addresses that hang the SoC |
| `rtos-exp/pktcap/` | baseband capture/sweep tools from the AGC slope-detection work (`avlive*`, `bbcap`, `bbsweep`, `chainph`, `pktcap`, `clkagc`) and RTOS loader scanners |
| `rtos-exp/live/` | live RTOS observation/flip scripts and their index files (data in the release) |
| `rtos-exp/slope/` | analysis scripts for the analog AGC picture (frame reconstruction, super-resolution, simulations) and the decoder buffer (`layout/cells.py` parses the 3 × 21-bit entries); small per-frequency text results |
| `dongle-sdr/` | PC-side analog preview and capture scripts for a Realtek USB Wi-Fi adapter used as an SDR (needs snokvist/wifi-sdr) |
| `goggles-scripts/` | LO sweep, dump analysis, Wi-Fi SSH, driver hot-swap and UART logging helpers |
| `kmod/` | minimal kernel modules used to probe the goggles' kernel ABI (`goggles-kernel-modules` notes) |
| `iqprobe/` | baseband register sweep tables (idle and `0x600–0xfff`) |
| `iq-2026-12-19/` | code behind `analysis/analog-iq-research.md`: on-goggles tools (`goggles/src`, `goggles/wo.c`), experiment scripts, host analysis, the analog launcher patch and the native-analog feature list |
| `rtos_mmio_map.tsv` | MMIO pages referenced by the RTOS, with code sites |

Safety notes for anyone re-running these on hardware are in `analysis/rtos-iq-hunt.md` (addresses that
hang the SoC, registers that stop the radio until a power-cycle, never reboot from the shell).
