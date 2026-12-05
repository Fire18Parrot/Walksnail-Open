# V1 baseband receive path — decode and corrections

Scope: the concrete receive (RX) path of the AR9201 `a7_rtos` baseband firmware,
from the AR8003 RF front end to the demodulated-slot descriptors the RTOS hands
upward. This document pins down the register-level evidence, **corrects three
claims from the earlier register inventory**, and states what the receive path
does and does not expose. It complements `rf-signal-chain.md` (architecture and
the "no raw-sample" verdict) and `rf-reassessment.md` (silicon and PHY spec);
where they disagree on an address, this document is the corrected one.

Each claim is tagged **[C]** confirmed (verified by disassembly or hardware),
**[I]** inference, or **[S]** speculation.

Evidence disassembly is `work/a7_rtos.bin` (the extracted CPU-3 RTOS payload,
load base `0x8a000000`). Scan scripts and their outputs are archived under
`work/opencode-scratch/` (see **Evidence files** at the end).

---

## 1. Payload geometry (read this before trusting any address)

**[C] The `a7_rtos.bin` payload loads at VA `0x8a000000`; file offset 0 maps to
`0x8a000000`.** Function prologues decoded at `VA - 0x8a000000` line up
(`mov ip, sp; push {…}`), and the symbol table `analysis/a7_rtos-symbols.tsv`
uses this base.

**[C] The entry point is `0x8a000800`**, i.e. `0x800` into the image. The raw
payload begins with a small header/vector area; code proper starts at the entry.

A reconstructed ELF wrapper is `work/opencode-scratch/a7.elf` (one `PT_LOAD`,
`p_vaddr = 0x8a000000`, `e_entry = 0x8a000800`, built by
`work/opencode-scratch/mkelf.py`). It has **no section headers**, so
`objdump -d` prints nothing; disassemble the raw payload with an explicit base
instead:

```sh
OBJ=work/toolchains/arm-linux-musleabihf-cross/bin/arm-linux-musleabihf-objdump
$OBJ -D -b binary -marm -EL --adjust-vma=0x8a000000 \
    --start-address=0x8a07d5a0 --stop-address=0x8a07d610 work/a7_rtos.bin
```

The RTOS payload is **ARM** (not Thumb-2); `mov ip, sp` encodes as
`0dc0a0e1` little-endian. (Many *userspace* Artosyn binaries are Thumb-2; the
A7 RTOS is not.)

---

## 2. Method and corrections

The earlier `0x6068` register inventory was produced by ad-hoc Capstone scans
(`work/opencode-scratch/rw_all.py`, `map6068.py`, `scan_addrs.py`). Re-checking
them against verified disassembly turned up a systematic base error and two
false claims. **Instruction addresses in the older scan outputs, and any doc
line that quotes them, are `+0x800` high.**

1. **[C] The `+0x800` address shift.** `rw_all.py` and `map6068.py` disassemble
   `work/a7_rtos.bin` with `BASE = 0x8a000800` — the *entry point* — instead of
   the real load base `0x8a000000`. Every **instruction address** they print is
   therefore `0x800` too large. The **register values** (`movw`/`movt`
   immediates) are correct, because they are absolute constants independent of
   the load base; only the attributed code site is wrong. To read an old scan
   line, subtract `0x800` from the instruction address. Example: the SPI helper
   quoted as `0x8a07deec` is truly at `0x8a07d6ec`; a "read of `0x6068100c` at
   `0x8a09696c`" is truly code at `0x8a09616c`.

2. **[C] `map6068.txt` per-function register lists are mis-attributed.**
   `map6068.py` takes true function ranges from the symbol TSV but then slices
   `data[s - 0x8a000800 :]`, i.e. it decodes the bytes `0x800` *past* each
   function. The register *set* it lists against a function actually belongs to
   the function body `0x800` earlier in the file. The global R/W **counts** are
   still valid (every pattern in the image was scanned once); the function
   **names** attached to them are not. Use `map6068.txt` for "which registers
   exist and how often they are touched", not for "which function touches them".

3. **[C] "SPI is write-only" is false — there is a readback path** (see §3).

4. **[C] The "only read of `0x6068100c`" is an artifact.** The decoder tracked a
   stale base register across the `+0x800`-shifted slice and mis-resolved a
   plain `ldr r5, [r0, #4]` (true `0x8a09616c`) as a load of `0x6068100c`. There
   is **no evidence of any `0x6068100c` read**; drop that row.

5. **[I] Registers reached only through a function-pointer / helper call are
   invisible to a linear immediate scan.** The SPI data register is read via the
   `read32` helper (§3), so a naive "find `ldr` with a `0x6068` base" scan misses
   it. Treat the inventory as a lower bound for indirectly-accessed registers.

---

## 3. SPI register block and the readback sequence [C]

The two AR8003/AR8003S transceivers are reached over an SSI/SPI controller
mapped at `0x60681000`. The register offsets match a DesignWare-SSI layout:

| Register | Offset | Role (from use) |
|---|---|---|
| `0x60681008` | `+0x08` | SSIENR — SPI enable (toggled 1→0 around a transfer) |
| `0x6068100c` | `+0x0c` | *not accessed* (the old inventory's read was an artifact) |
| `0x60681010` | `+0x10` | SER — slave/transfer start |
| `0x60681028` | `+0x28` | SR — status (polled: busy / TFE / RFNE bits) |
| `0x60681060` | `+0x60` | DR — data register (TX writes, RX reads) |

Two one-instruction MMIO accessors are used throughout the RF code:

```text
0x8a1af6e0  read32 :  ldr r0, [r0] ; bx lr      (r0 = *addr)
0x8a1af6e8  write32:  str r1, [r0] ; bx lr      (*addr = r1)
0x8a1af6f0  read16 :  ldrh r0, [r0] ; bx lr
```

The readback routine (true `0x8a07d5a0`–`0x8a07d60c`, inside the RF
register-access path reached from the `read_rf_reg` CLI handler) is:

```text
8a07d5a4  write32(0x60681060, r4)      ; DR <- register/command byte
8a07d5b4  write32(0x60681010, 1)       ; SER: start transfer
8a07d5c4: r0 = read32(0x60681028)      ; poll status
8a07d5d0  tst r0, #4                    ;   wait for bit2
8a07d5d4  beq 0x8a07d5c4
8a07d5d8  ands r4, r0, #1               ;   and bit0 clear
8a07d5dc  bne 0x8a07d5c4
8a07d5e0  r0 = read32(0x60681060)      ; drain DR x3
8a07d5ec  r0 = read32(0x60681060)
8a07d5f8  r0 = read32(0x60681060)
8a07d604  mov r5, r0                    ; keep the last byte
          …                             ; later: uxtb r0, r5  (8-bit result)
```

**[C] So the SPI link reads as well as writes.** The result is one **8-bit
register value** (`uxtb`), i.e. an RF/BB register readback — *not* a sample
stream. This corrects `rf-signal-chain.md`'s implied "write-only SPI"; it does
**not** change the overall verdict, because the readback is a single
configuration/status byte, not a time-domain capture. This is the mechanism
behind the `read_rf_reg`/`read_bb_reg` diagnostics documented in
`baseband-cli.md`.

---

## 4. Receive register map (corrected) [C]

Registers actually touched on the RX side. Each row below was re-derived by a
**corrected scan at base `0x8a000000`** over the true function body (not from
`map6068.txt`, whose RX-ISR rows were shifted and wrong — e.g. it listed
`0x60680028`/`0x60680514`/`0x6068051c`/`0x606805c0` for `rx_br_end_isr`, none of
which the true body touches):

| Register(s) (direct `movw`/`movt`) | Function (true addr) | Role |
|---|---|---|
| `0x60680000`, `0x60680344` | `rx_slot_rdout_isr` (`0x8a0588dc`) | RX slot IRQ: status read + ack bit (`orr #1`/`bic #1`) |
| `0x60680000`, `0x6068018c`, `0x6068037c`, `0x60680450`, `0x606804dc`, `0x606805d0`, `0x606805dc` | `rx_br_end_isr` (`0x8a058220`) | broadcast / slot-end IRQ bookkeeping |
| `0x606804b0`, `0x606804e0` | `fch_dec_isr` (`0x8a057d28`) | frame-control (FCH) decode IRQ |
| `0x6068001c`, `0x60680040`–`0x60680064`, `0x60680308`, `0x60680340` | baseband init (`0x8a066d7c`) | DMA bases: TX interleave `0x6068001c`, RX de-interleave `0x60680308`, LDPC/HARQ `0x60680340` |
| `0x606800c0` | `rf8003_init` (`0x8a07df54`), `rf8003s_init` (`0x8a096364`) | RF chip-select / chain mode (`bic`/`orr`) |

**[C, indirect] The RX slot-descriptor pointer is `0x606804e4`.** It is read
through a struct base, not a direct literal, so the immediate scan above does not
list it; `rf-signal-chain.md` verified it on hardware (`0x606804e4 = 0x30140000`
when a VTX is linked, `0` otherwise). **[C] LNA/PA front-end control** exists
(`bb_ctrl_fem`, `lna_pa_close_all`, `config_lna_bypass` in `baseband-cli.md`) but
is not a single fixed `0x6068` literal in `bb_lna_ctrl`; the old inventory's
`0x60680234` attribution there was a `map6068.txt` artifact and is dropped.

Regenerate this table with the corrected scanner (true base, per-function):

```sh
work/venv/bin/python work/opencode-scratch/map6068_true.py   # BASE = 0x8a000000
```

---

## 5. Receive path, end to end [C except where noted]

```text
         2.4/5.8 GHz
            │
   ┌────────▼─────────┐   ┌──────────────────┐
   │ WiFi FEM 8575/    │   │ AR8003  (chain 1)│  SPI dev 5  ── config/status
   │ 85337  PA/LNA/TR  ├──▶│ AR8003S (chain 2)│  SPI dev 7  ──┐ bytes only
   └───────────────────┘   └─────────┬────────┘               │ (§3 readback)
       LNA/PA ctrl                    │ downconvert + ADC       │
       0x60680234                     ▼ (inside AR8003)         │
                          ┌──────────────────────┐             │
                          │ AR9201 baseband PHY   │  MMIO 0x60680000
                          │  OFDM demod + LDPC/HARQ│  (pages 0x100 apart)
                          └───────────┬───────────┘             │
            de-interleave 0x60680308 ─┤                         │
                   LDPC/HARQ 0x60680340│  DMA to 0x30140000/..170000
                                       ▼
                       ┌───────────────────────────┐
                       │ RX slot descriptors         │  desc ptr @ 0x606804e4
                       │ status @ 0x60680000         │  (= 0x30140000 when linked)
                       └───────────┬─────────────────┘
          rx_slot_rdout_isr ───────┤  (0x8a0588dc): read status + desc ptr,
          fch_dec_isr / rx_br_end  │   ack IRQ @0x60680344, walk desc array,
                                   ▼   popcount per-slot bitmask
                       ┌───────────────────────────┐
                       │ ICC queues  (IDs 5/7/1/0)  │  → Linux A7 (/dev/baseband)
                       └───────────┬─────────────────┘
                                   ▼
                  ar_element_bb_dev_bm_video_sink_pad_buffer_chain
                  ar_element_bb_ap_sub_sink_save_data_to_file (bb_dump → /tmp)
                                   ▼
                          decoded payload (digital link)
```

Key points:

- **[C] The ADC lives inside the AR8003**, and its output feeds the hardware OFDM
  demodulator directly; it is never placed in a CPU-readable buffer. The only
  CPU-visible `0x6068` DMA regions are FEC buffers (TX interleave, RX
  de-interleave, LDPC/HARQ), confirmed by the init routine and by the
  `/dev/mem` probe in `rf-signal-chain.md`.
- **[C] The ISR consumes demodulated slot descriptors**, popcounting a per-slot
  bitmask — it counts received slots, not samples.
- **[C] SPI carries only configuration and single-byte register reads** (§3), so
  it is not a sample transport either.
- **[I] There is no software-defined-radio path on the V1.** Every RX touchpoint
  is a demod/FEC/IRQ register or a decoded-slot descriptor; nothing addresses a
  time-domain sample buffer. This matches, and does not revise, the conclusions
  in `rf-signal-chain.md` and `rf-reassessment.md` — it only fixes the addresses
  and the SPI-direction claim used to reach them.

---

## 6. Evidence files

Archived under `work/opencode-scratch/` (not committed; `work/` is gitignored):

| File | What it is |
|---|---|
| `a7.elf` | reconstructed ELF wrapper of `a7_rtos.bin` (no sections; see §1) |
| `mkelf.py` | builds `a7.elf` from a raw payload + base |
| `rw_all.py` / `rw_all.tsv` | linear `0x6068` load/store scan — **addresses `+0x800`** |
| `map6068.py` / `map6068.txt` | per-function register map — **shifted attribution (§2.2); do not trust** |
| `map6068_true.py` | corrected per-function register map (base `0x8a000000`); regenerates §4 |
| `scan_addrs.py`, `scan2.py`, `consts_all.txt`, `addr_scan.txt` | constant/address scans |
| `callers.py`, `refs.py`, `refs2.py`, `fn.py`, `findconst.py` | cross-reference helpers |
| `loops.py`..`loops4.py`, `burst.py`, `xfer.py` | DR-drain / loop probes |
| `initdump.py` / `initdump.txt` | init-call enumeration |
| `grdsvc.asm`, `arfpv.asm` | userspace ground-service / `ar_fpv` disassembly (reference) |
| `dtb.dts` / `dtb.fdt` | decoded V1 device tree |

The committed source of truth stays `work/a7_rtos.bin` plus
`analysis/a7_rtos-symbols.tsv`; regenerate any scan from those with the true
base `0x8a000000`.
