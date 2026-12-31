# Custom firmware: credentials, artifacts and layout

Reference for building and writing modified images. To install, see
[`../docs/install.md`](../docs/install.md); for raw writes, [`README.md`](README.md).

There are three ways to get modified firmware onto the goggles:

- a root shell over USB (`tools/goggles-usb-root.py`), for files under `/local` and
  partitions that are not in use;
- an SD update with an all-zero signature and a correct SHA-256 (how the 39.44.27 image
  works);
- the U-Boot console, for raw partition writes.

## Known credentials (established)

| Build | Linux root | U-Boot console |
|---|---|---|
| alpha `20.22.4` | `artosyn` | `welcome2anddy` (plaintext strcmp) |
| `23.23.4` | unknown (`$1$ShTcuFXK$…`) | `welcome2anddy` (plaintext strcmp) |
| V1 `39.44.18` | unknown (`$1$ShTcuFXK$…`) | MD5 digest `83c8629b…` (unknown) |
| V1 U-Boot **patched** | — | `welcome2anddy` |

## Artifacts

| File | Contents |
|---|---|
| `work/uboot0_v1_welcome2anddy.img` | V1 `39.44.18` U-Boot with the MD5 digest replaced by `MD5("welcome2anddy")`; non-secure byte-sum header fixed |
| `work/userapp0_walksnail-open_full.img` | V1 39.44.18 `userapp` JFFS2 + plugin layer, padded to `0xD00000` |
| `work/gnd39/kernel_artosyn.img` | patched V1 `gnd2426` kernel, root hash = `artosyn` |
| `work/alpha_walksnail-open.img` | alpha `userapp` JFFS2 + plugin layer, padded to `0x1d20000` (alpha-base alternative) |
| `tools/patch_uboot_password.py` | patch an MD5 or plaintext U-Boot password, fix checksum |

Checksums: `flash/SHA256SUMS`; SD bundle `work/flash-sd/`.

## Layout

The full UART sequence is in [`../docs/install-uart.md`](../docs/install-uart.md).

Alpha uses a single `userapp` at `0x1050000`; 39.44.18 uses
`userapp0 0x1060000` / `userapp1 0x1D60000` and a separate `uiapp`. `uboot0`
is at `0x740000` and `kernel` at `0x840000` in both. The official 39.44.18
update supplies the 39 GPT and DTB; the patched `gnd2426` kernel supplies the V1 ground kernel with the
known root hash.

Alternative alpha-base install: on the alpha firmware, write
`work/alpha_walksnail-open.img` at `0x1050000` (length `0x1d20000`) and keep the
alpha layout. This is simpler but only gives the plugin layer, not the 39
userland.
