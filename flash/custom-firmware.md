# Custom (unlocked) firmware — plan and artifacts

Two-stage approach: flash a *signed* ancient build to obtain write access, then
raw-write a modified, unsigned firmware. Signatures only matter to the stock
updater; once you have Linux root or the U-Boot console, you write flash
directly.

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

## Confirmed sequence (39.44.18 userland)

This is the path that is known to work on hardware and matches the shipped
Walksnail-Open images. Passwords are lowercase exactly.

1. **Flash the signed alpha 20.22.4 first.** Rename the official
   `Avatar_Gnd_20.22.4.img` to a higher filename version (e.g.
   `Avatar_Gnd_99.99.99.img`) and run the goggles' normal SD update. The rename
   bypasses only the filename-based anti-downgrade check; the payload is still
   the signed alpha image. Result: root / `artosyn`, U-Boot /
   `welcome2anddy`, alpha single-userapp layout.
2. **Apply the official 39.44.18 OTA** from the alpha system. It rewrites the
   GPT to the 39 layout and writes `userapp0`, `uiapp`, `dtb0`, `optee0`,
   `uboot0` and `a7_rtos`, but **ships no kernel**. The alpha kernel survives,
   so root stays `artosyn`. The 39 OTA also replaces `uboot0`, so the console
   token becomes unknown again.
3. **Write the patched V1 U-Boot from the Linux root shell** (`uboot0` is not
   mounted, so this is safe): `sh /record/write-mtd.sh uboot0 uboot0.img`.
   Power-cycle; the console password is `welcome2anddy` again.
4. **Write the modified 39 `userapp` and patched `gnd2426` kernel from U-Boot**
   with `qspi update` (see [`README.md`](README.md)). `userapp0` is the live
   `/local` slot and must not be written from Linux.

Layout: alpha uses a single `userapp` at `0x1050000`; 39.44.18 uses
`userapp0 0x1060000` / `userapp1 0x1D60000` and a separate `uiapp`. `uboot0`
is at `0x740000` and `kernel` at `0x840000` in both. Step 2 supplies the 39 GPT
and DTB; the patched `gnd2426` kernel supplies the V1 ground kernel with the
known root hash.

Alternative alpha-base install: after step 1, write
`work/alpha_walksnail-open.img` at `0x1050000` (length `0x1d20000`) and keep the
alpha layout. This is simpler but only gives the plugin layer, not the 39
userland.
