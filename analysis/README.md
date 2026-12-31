# Walksnail-Open analysis index

Reverse-engineering notes for the Walksnail Avatar HD Goggles V1
(`Avatar_Gnd_39.44.18.img`, board type 0). Each document separates confirmed
findings from inferences and cites file paths, addresses or command output.

These are **dated working notes, not user guides**. For what works today see
[`../docs/status.md`](../docs/status.md). Notes with a box at the top are archived or were
partly overturned; the box says what replaced them.

| Document | Contents |
|---|---|
| `bootchain.md` | ROM -> SPL -> U-Boot -> Linux -> rcS -> `run.sh`; partition map; GPT/`part_info`; trust boundaries |
| `baseband-rtos.md` | `a7_rtos` image format, `boot_assist` loading, CPU 3 start, why custom RTOS is feasible |
| `baseband-cli.md` | 46 RTOS baseband CLI commands, RF/BB register access, what `bb_dump` saves |
| `device-bootlog.md` | live V1 boot log: build mismatch vs OTA, kernel MTD layout, SPL nonsec load |
| `alpha-bootlog.md` | annotated alpha (20.22.4) UART boot log: root shell, boot chain, alpha vs 39.x partition layout, SD OTA verify, DVR MP4 surface |
| `ota-signature.md` | OTRA signature = raw RSA (e=65537, SHA-256 over payload from 0x160); verifier tool |
| `ota-patching.md` | safe OTA header edits, the signed-region boundary, and `tools/ota_patch.py` |
| `v1-backport-39.44.27.md` | 39.44.27 (no V1 image) backported to V1: partition diff, IMU moved to `/dev/ar_imu`, zero-signature acceptance in `rsa_verify_image`, SD/U-Boot install + rollback |
| `old-firmware-root.md` | old-firmware root hashes; alpha 20.22.4 root = `artosyn` |
| `password-cracking.md` | archived: crack targets and completed spaces |
| `a7_rtos-symbols.tsv` | 9224 name/reference rows recovered from `a7_rtos.bin` |
| `a7_rtos-idents.tsv` | 4629 identifier-like names with approximate function addresses |
| `userspace-inventory.md` | ELF inventory of `work/fs/userapp` binaries, libraries and modules |
| `firmware-inventory.md` / `.json` | Partition offsets, sizes, hashes and variant differences across V1/X/Lite/Mini/SE/Sky |
| `goggles-x.md` | Avatar Goggles X: confirmed root over USB HID `ucmd`, plugin port; shared OTA key; the DDR 2400 vs 2133 brick mode; "never write SPL to X" |
| `qemu.md` | QEMU status: stock kernel boots on the custom `-M artosyn` machine to late init (RTOS/ICC-blocked); user-mode emulation and virtual devices |
| `sd-boot.md` | booting a custom initramfs/userland from the SD card via U-Boot (no flash): uImage ramdisk, `initrd_high`, uncompressed cpio, `rdinit=` |
| `exploit-surface.md` | boot-time root parsing of removable media: `/record` inputs, call graph, boundedness, the `fpv_get_freq_table` stack-smash, MP4/FFmpeg vector, virtual-card testing |
| `rf-signal-chain.md` | RF8003 SPI pair, baseband register space, evidence for/against raw sample access |
| `rf-reassessment.md` | rigorous RF feasibility: exact silicon (AR9201 + AR8003/AR8003S 2-chain), full PHY spec (2.4/5.8 GHz, 1.25–40 MHz, BPSK–256QAM, LDPC/HARQ, TX2/RX4), incompatibility with DJI O3/O4, RubyFPV, OpenIPC/WFB‑NG, analog impossibility, evidence/confidence table |
| `userspace-video.md` | video/display/UI pipeline, device nodes, DBus interfaces, instrumentation points |
| `key-input.md` | keypad UDP protocol, BACK long-press, modmenu design |
| `ar9201-analog-iq.md` | AR8030 -> AR9201 register mapping for a raw-I/Q analog receiver, the software (`tools/analog/iqlib.h`, `iqrecv`, `iqtest`) and the **negative hardware result** (2026-12-11): the AR9201 has no CPU-visible sample tap, so the AGC path is the goggles' analog route |
| `analog-iq-research.md` | **summary of the 2026-12-19 analog/raw-I/Q hunt**: every reachable receive stage tested and closed (RF8003S full bit sweep, LO push, DMA, clock divider, 40 MHz, equalizer bypass, SRAM, MON_OUT, M7); the gain loop (~100 kHz, no phase) is the software ceiling; baseband-restart fix for avlive; safety list. Log: `analog-iq-research-log.md`; code: `research/iq-2026-12-19/` |
| `ar8030-tap-vs-ar9201.md` | why AnalogAscention's AR8030 sample tap has no AR9201 counterpart |
| `rtos-iq-hunt.md` | live RTOS image identity, repack tool, MMIO map, raw-IQ hunt log, AR8030 sample-tap hypothesis and the `iqprobe` experiment |
| `goggles-session-runbook.md` | archived: ordered, mostly read-only checklist for a December 2026 session (LO-word check, `iqprobe watch`, analog spectrum, Wi-Fi driver load) |
| `ar8030-kinship.md` | AR9201 vs AR8030: a shared baseband sub-block (9201 `0x240`–`0x2ff` = 8030 `0xc10`–`0xccf`), why the AR8030 status bank/taps have no 2 KiB-block counterpart, the step-gating gap in the old sweeps and `iqprobe watch`, and an AR8030-VTX interop test |
| `ar8020-sdk.md` (local only, not published: describes vendor SDK internals) | The Artosyn AR8020 SDK: no I/Q or capture API, a named AR8003S driver, a code base shared with our RTOS |
| `receive-path.md` | RX path RF→demod→ISR→ICC; SPI readback sequence; corrects the `0x6068` inventory's `+0x800` address shift and the "SPI write-only" claim |
| `vtx-root.md` | 1S VTX V2 update/root paths, clean-system injection, SD preparation |
| `webui.md` | browser mod menu, routes, musl `stat` workaround, security |
| `plugin-video-api.md` | plugin-facing video surface: lowdelay D-Bus signatures, mcam method list, TCP 6222 command server, recording/overlay paths, capability matrix, confidence table |
| `baseband-interface.md` | Linux <-> A7 RTOS interface: `/dev/baseband` ioctls, command/RPC envelopes, ICC memory and mailbox |

Supporting host tooling lives in `tools/`:

| Tool | Purpose |
|---|---|
| `tools/armdis.py` | ARM/Thumb disassembler for ELF or raw images |
| `tools/rtosmap.py` | Map RTOS string names to code references and function starts |
| `tools/rtos_names.py` | Dump the full RTOS name/reference table |
| `tools/rtos_mmio_map.py` | Every MMIO page the RTOS touches (movw/movt + followed offsets), DTB-named or not; `--block` lists registers with function names |
| `tools/iqprobe_allowlist.py` | Classify baseband words (rx/other/unref/deny) from the RTOS image for the iqflip write allowlist |
| `tools/iqspectrum_analyze.py` | Analyse `iqprobe spectrum` TSV: energy update rate, dB span, and mean energy binned by a candidate channel-state register (power spectrum) |
| `tools/patch-kernel-root.py` | Patch the root md5crypt hash in an Artosyn uImage kernel (nested LZ4 literals), recompute uImage CRCs, and deep-verify the decoded initramfs passwd |

Raw work products (not committed) are under `work/`: extracted partitions,
decompressed firmware trees, `vmlinux.bin`, `a7_rtos.bin`, `uboot.bin`, the
built `userapp` JFFS2 images and the QEMU test sysroot.
