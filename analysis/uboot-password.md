# U-Boot command authorization / "uboot password"

Status: static analysis of `work/uboot.bin` (V1) plus community references.
The console password has not been recovered; cracking is in progress.

## The check

- Prompt string: `### Please input uboot password: ###` at file offset `0x62369`.
- The verifying routine starts at `0x81c1dbf8`. It:
  1. reads the entered line into a buffer,
  2. computes `MD5(input)` via `0x81c22580` (MD5 init/update/final calls at
     `0x81c222b0`/`0x81c22408`/`0x81c224ac`; MD5 constants at file `0x222e0`),
  3. compares the 16-byte digest to a stored constant at `0x81c51ff7`:
     `83 c8 62 9b 28 f3 6b 88 e9 70 c2 95 2c 17 49 49`.
- A second 16-byte constant sits just before it at `0x81c51fc8`:
  `a2 a0 d0 eb e5 b9 33 44 87 c0 68 b6 b7 26 99 c7`.
- The prompt branch is reachable only when a runtime flag at `0x81c8b1f5` (BSS)
  is in a particular state; the stock V1 `env0` defines no password variable.

## Older builds use a plaintext password (solved)

The alpha (`Avatar_Gnd_20.22.4`) and 23.23.4 U-Boots do **not** use MD5. Their
check at `0x81c1dbf8` runs `strcmp(input, <literal>)` (`bl 0x81c4f610`) and the
literal is a plain string:

- alpha 20.22.4 U-Boot (`Jun 25 2022`): literal at `0x81c61cef` = **`welcome2anddy`**
- 23.23.4 U-Boot: literal at `0x81c61cf7` = **`welcome2anddy`**

So the U-Boot console password on those builds is `welcome2anddy`.

The newer V1 39.44.18 U-Boot replaced the `strcmp` with an MD5 compare against a
16-byte digest (`0x81c51ff7` = `83c8629b…`); `welcome2anddy` and variants do not
match it. (The old U-Boots also contain the 16-byte constant
`a2a0d0eb…` at `0x81c51b60`, but they are not the password for those builds.)

## What the community established (same vendor U-Boot)

Artosyn/Artousb U-Boot is shared across devices (Walksnail-class FPV, XREAL
glasses, Tuya/DVR boards). Two independent references:

- The generic BSP source (`tuya/tuya-bsp-gpl-public-components`,
  `uboot-2013.10/common/main.c`) has `passwd_check()` with the identical prompt
  and an MD5 digest (`typwd`, default `14adaa227de47f4db5701c4f96fd3b25`).
  It is gated by an NVRAM flag `persist.uboot.enter == "on"`.
- `mh1412/Artosyn-Reverse-Engineering` (`docs/firmware/gnd485-ram-boot.md`)
  states the dispatch "hashes the first command token with MD5 and compares a
  stored digest before enabling commands". They did **not** recover the token;
  they patched the digest in the U-Boot image (8 AArch64 instructions) and fixed
  the uImage CRC plus the compact OTRA checksum, then programmed U-Boot0.

So the "password" is a magic **first command token** whose MD5 is the stored
digest, not a human password. It is not documented in any public source found.

## Cracking status

Target (primary): `83c8629b28f36b88e970c2952c174949` (MD5, unsalted).

Attempted without success:
- `rockyou.txt` (14.3M) with the `d3ad0ne` rule set (~489B candidates).
- A 448k-line dictionary of every printable string in the V1/Sky firmware
  (`uboot.bin`, `a7_rtos.bin`, `vmlinux.bin`, `userapp`, initramfs, env).
- Numeric masks up to 10 digits; `[a-z]<=6`, `[A-Z]<=6`, `[a-z0-9]<=6`,
  `[a-zA-Z0-9]<=5`; 8 hex; `?a<=6`.
- Online reverse-lookup databases returned nothing.

Completed without success (GPU, RTX 2060, ~17–30 GH/s):
- `[a-z0-9]^8`, `[a-zA-Z0-9]^7`, `?a^6`, `?a^7`, `[a-z0-9]^7`
- firmware dictionary and rockyou with best66/dive/toggles rules, and rockyou
  hybrids with `?d`, `?d?d?d`, `?d?d?d?d`, `?s?d?d?d`.

**Result: not found.** Every generic space up to 7 printable characters, plus
the dictionaries and rule sets, is exhausted. The token is almost certainly a
longer or random vendor secret. The community outcome (patching the digest) is
consistent with this.

Remaining low-probability options: `[a-zA-Z0-9]^8` (~2.4 h) and heavier rule
sets; not recommended before trying the bypass routes or dumping the device's
own `uboot0`.

## Bypass options (no crack required)

1. **Rewrite the U-Boot environment** (`env0`, absolute QSPI `0x6a0000`, 64 KiB,
   CRC32 only, not signed) to change `bootcmd` so the console is never needed.
   Requires any flash write channel.
2. **Patch the password digest in U-Boot** to `MD5(<known token>)`. The digest is
   a plain 16-byte literal in the image, so the patch is trivial; the hard part
   is the write channel and, if the secure SPL path is active, the U-Boot image
   signature. V1 `env` uses `bootm_boot_mode=nosec` and `verify=0`, so the
   checksum-only path is likely.
3. **Boot entirely from USB in RAM** with `usb start` + `fatload` + `bootm`
   (kernel/DTB are not signature-checked in nosec mode). Still needs the console
   unless `bootcmd` is changed via option 1.
4. **External SPI programmer** on the QSPI flash to write `env0` or `uboot0`
   directly, bypassing U-Boot entirely.

All of these are write operations and were explicitly deferred ("do not flash").
The live Linux OS, if reachable as root over UART, would also provide a write
channel (`fw_setenv`, `flash_erase`/`dd`), but that is again a flash write.
