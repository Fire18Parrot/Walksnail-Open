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
| `work/alpha_opensnail.img` | alpha `userapp` JFFS2 + OpenSnail plugin layer, padded to `0x1d20000` |
| `work/userapp0_opensnail_full.img` | V1 `userapp` JFFS2 + plugin layer, padded to `0xD00000` |
| `tools/patch_uboot_password.py` | patch an MD5 or plaintext U-Boot password, fix checksum |

Checksums: `flash/SHA256SUMS`; SD bundle `work/flash-sd/`.

## Recommended sequence

1. **First, try `welcome2anddy` at the current goggles U-Boot prompt** (tap Enter
   during `bootdelay`). The unit runs a Mar 2026 U-Boot; if it still uses the
   plaintext check, the console opens with no flashing at all, and we can dump
   the current kernel/U-Boot/env first.
2. If that fails, **flash the signed alpha** with the official recovery
   (`walksnail-upgrade-sirius-0.0.0.1.img`, hold `u`). Boot it: root/`artosyn`,
   U-Boot/`welcome2anddy`.
3. From the alpha root shell, write the modified `userapp`
   (`work/alpha_opensnail.img`) into the alpha `userapp` partition (absolute
   `0x1050000`, length `0x1d20000`), or optionally write the patched V1 U-Boot
   and a newer layout.

Layout note: the alpha uses a single `userapp` at absolute `0x1050000`; the
newer 39.44.18 layout uses `userapp0 0x1060000` / `userapp1 0x1D60000` and a
separate `uiapp`. `uboot0` is at `0x740000` in both. Mixing layouts requires
writing a matching kernel/DTB and GPT, and we do **not** have the ground 39.44.18
kernel (only the Sky one, whose machine compatible does not match V1).

## Open decision

Final base firmware: keep the alpha (old layout, everything known and
buildable), or attempt the newer 39.44.18 (needs a ground kernel + new GPT).
Step 1 above (trying `welcome2anddy`) could let us dump the current build's
kernel and build a modified version of what is already on the device.
