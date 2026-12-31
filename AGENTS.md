# AGENTS.md — Walksnail-Open working guide

This file is for any agent (or human) working in this repository. Read it before
touching firmware, flash scripts, device partitions, the VTX, or the published
site. It records the things that are easy to get wrong and the commands that are
known to work.

---

## 0. TL;DR

- **Project:** reverse engineering + open firmware for the Walksnail Avatar HD
  Goggles V1 (Fat Shark Dominator HD), Artosyn **AR9201**. A plugin layer and
  two menus (on-screen + browser) run on the goggles. A separate VTX research
  track lives in `analysis/vtx-root.md`.
- **Goggles root chain:** signed **alpha 20.22.4** first → official
  **39.44.18** OTA → patched U-Boot → Walksnail-Open userapp + kernel. Never start
  with the modified userapp on a stock unit.
- **Credentials are lowercase exactly:** Linux root **`artosyn`**, U-Boot
  console **`welcome2anddy`** (alpha and patched V1 U-Boot).
- **Danger points:** writing `userapp0` from Linux (it is the live `/local`
  slot), writing a bad `uboot0` (can brick the bootloader), interrupting
  `qspi update`/an OTA, killing `GlassesUI` (holds UDP 6222 in D-state), and the
  VTX PA (damaged; always use a dummy load).
- **Build/test:** `tools/plugin-test.sh`, `tools/build-userapp-image.sh`,
  `tools/patch-kernel-root.py`, `tools/patch_uboot_password.py`,
  `tools/qemu/firmware-test.sh`.
- **Never commit vendor firmware or extracted vendor trees.** `*.img`, `work/`
  and `extracted/` are gitignored. Prebuilt Walksnail-Open images live in the GitHub
  Release `images-39.44.18`, not in the git tree.
- **Docs/site:** edit `docs/`, keep `docs/_config.yml` nav current, push, then
  check the Pages build.

---

## 1. Golden rules

1. **Read before you flash.** The install chain is in `docs/install.md`; the
   detailed offset/rollback notes are in `flash/README.md` and
   `flash/recovery.md`.
2. **The normal install is over USB, without the alpha.** `tools/goggles-usb-root.py`
   gives root and `tools/goggles-flash.py` installs (`docs/install.md`). The
   alpha 20.22.4 chain is only for the UART route (`docs/install-uart.md`).
3. **Do not write the live userapp from Linux.** On V1 `part_info=27479`
   (`0x6B57`), bit 11 is set, so `userapp0` is selected and mounted at `/local`.
   Write `userapp0`/`userapp1` from the U-Boot console. `uboot0` is not mounted
   and can be written from Linux with `flash/write-mtd.sh`.
4. **Never interrupt** `qspi update`, `flash_erase`/`dd` on a critical partition,
   or an official OTA. Keep a fan on the board.
5. **3.3 V UART only.** Do not use 5 V or RS-232 levels on the UART0 pads.
6. **Do not kill or restart `GlassesUI`.** Stale display threads can hold UDP
   port 6222 and break the stock keys until a power cycle.
7. **VTX PA is damaged.** Use a dummy load for any RF output. Do not run
   `prpa`/OTA-prepare or blind HID flashes unsupervised; a bad VTX state may not
   be recoverable without physical power-cycling.
8. **Keep backups.** `write-mtd.sh` backs up to `/record`; keep
   `stock-userapp-recovery.img`, the alpha OTA, and the official 39.44.18 OTA.
9. **No vendor firmware in git.** The repo publishes notes, tools and our
   images; official OTAs and extracted trees stay in `work/`/`extracted/`.
10. **Persist evidence.** New findings go in `analysis/*.md` (confirmed vs
    inferred) and, when user-facing, `docs/*.md`. Commit them.

---

## 2. Repository map

```
analysis/        reverse-engineering notes, inventories, boot logs, VTX notes
flash/           flash/recovery docs, write-mtd.sh, stage-sd.sh, SD kits
plugin-layer/    source of /local/plugins: pluginctl, supervisor, examples
tools/           host tools: OTA/JFFS2/kernel/U-Boot, QEMU, plugin tests
docs/            GitHub Pages site (Jekyll/minima), images, install/prebuilt
dist/            release bundle staging (images are gitignored)
work/            local extracted trees, built images, toolchains, venv (ignored)
extracted/       vendor firmware extracts (ignored)
```

Key files:

| Path | Why it matters |
|---|---|
| `docs/install.md` | the normal install over USB |
| `docs/install-uart.md` | the UART chain through the alpha firmware, offsets, recovery |
| `docs/prebuilt.md` | release assets + from-OTA build |
| `flash/README.md` | detailed U-Boot/raw-write procedure |
| `flash/recovery.md` | official `u`-key recovery, USB boot, brick recovery |
| `flash/write-mtd.sh` | name-based MTD writer (backup + erase + readback) |
| `flash/stage-sd.sh` | copies userapp/kernel/uboot/writer to a FAT SD |
| `analysis/bootchain.md` | partition map, `qspi` semantics, `part_info` |
| `analysis/old-firmware-root.md` | root hashes, alpha, patched gnd2426 |
| `analysis/vtx-root.md` | VTX update/root/HID/clean-system research |
| `plugin-layer/overlay/plugins/` | what gets installed into `/local/plugins` |
| `tools/build-userapp-image.sh` | from-OTA userapp build (jefferson + mkfs) |
| `tools/mk-userapp-jffs2.sh` | padded JFFS2 builder |
| `tools/patch-kernel-root.py` | root hash patch + uImage CRC + deep verify |
| `tools/patch_uboot_password.py` | U-Boot password patch + checksum |
| `tools/plugin-test.sh` | host-side plugin lifecycle test |

---

## 3. Environment and local tooling

The repository is developed on Linux with a local `work/` tree. Typical paths:

| Tool | Path |
|---|---|
| Python venv | `work/venv/bin/python` |
| Jefferson (JFFS2) | `work/venv/bin/jefferson` |
| `mkfs.jffs2` | `work/tools/mtd/usr/bin/mkfs.jffs2` (mtd-utils 2.3.1) |
| ARM cross toolchain | `work/toolchains/arm-linux-musleabihf-cross/bin/` |
| QEMU system ARM | `work/qemu/src/build/qemu-system-arm` |
| SSH helper (session) | `/tmp/opencode/gssh3.sh` (optional) |

Rules:

- **Builds:** use **at least 8 parallel jobs** (`-j 8` or higher) for make,
  ninja, cmake, cargo, etc., unless the machine cannot handle it.
- Use the cross `objdump` for firmware disassembly:
  ```sh
  work/toolchains/arm-linux-musleabihf-cross/bin/arm-linux-musleabihf-objdump \
      -d -M force-thumb <elf>
  ```
  Many Artosyn binaries are **Thumb-2**; plain ARM disassembly is misleading.
- Python dependencies seen in the tools: `cryptography`, `pylibfdt`, `liblzo2`
  (for `otra_extract.py`), `jefferson`. Prefer the `work/venv` interpreter.

---

## 4. Build commands

### 4.1 Plugin layer tests

```sh
tools/plugin-test.sh          # fast install/start/stop/deps/pack checks
tools/plugin-test.sh --long   # also runs the supervisor ~18 s
```

These run in a throwaway `/tmp` directory; they do not touch the device or the
repo.

### 4.2 Userapp image (from the official OTA)

```sh
tools/build-userapp-image.sh Avatar_Gnd_39.44.18.img work/userapp0_walksnail-open_full.img
```

It extracts `userapp0.img`, extracts the JFFS2 with `jefferson`, overlays
`plugin-layer/overlay/plugins`, adds `/local/plugins` to `PATH`, inserts the
`pluginctl boot` hook before the main `exit` in `shell/run.sh`, and pads to
`0xD00000`.

Overrides:

```sh
JEFFERSON=/usr/local/bin/jefferson \
MKFS_JFFS2=/usr/sbin/mkfs.jffs2 \
tools/build-userapp-image.sh Avatar_Gnd_39.44.18.img out.img
```

Padded JFFS2 only (already-extracted tree):

```sh
tools/mk-userapp-jffs2.sh work/fs/userapp work/userapp0_walksnail-open_full.img
```

Expected release hash:
`3679668a2dc0b3224bc45ce2e1959ba4af24885293fe97e5915d03a8e179cf0d`.
A fresh build can differ because JFFS2 stores timestamps; content is
equivalent.

### 4.3 Patched kernel (root = artosyn)

```sh
python3 tools/patch-kernel-root.py \
    work/gnd2426_extracted/kernel.img work/gnd39/kernel_artosyn.img --password artosyn
python3 tools/patch-kernel-root.py --verify-only work/gnd39/kernel_artosyn.img
```

Expected hash:
`9cb42d14b8cf36fad1b7e3179f287655f713779b2c82ed674843cbbc877cbff7`.

The patch replaces the md5crypt hash in the nested LZ4/cpio initramfs and
recomputes both uImage CRCs. `--verify-only` decodes the initramfs and checks
`/etc/passwd`.

### 4.4 Patched U-Boot (welcome2anddy)

```sh
python3 tools/otra_extract.py Avatar_Gnd_39.44.18.img work/gnd_extracted
python3 tools/patch_uboot_password.py \
    work/gnd_extracted/uboot0.img welcome2anddy \
    work/uboot0_v1_welcome2anddy.img --scheme md5
```

Expected hash:
`58c07b1ed04a625a9d3ec0b2d66170fb80b7a6823e4ced9a8ec258c6d7c41eef`.

The V1 39.44.18 U-Boot uses `MD5(input)` against a 16-byte literal; the tool
also fixes the non-secure image checksum. Alpha/23.23.4 use plaintext strcmp
(`--scheme plain`).

### 4.5 Stock recovery image

Pad `work/gnd_extracted/userapp0.img` to `0xD00000` with `0xff` (see
`docs/prebuilt.md`). Expected hash:
`5fc91cf1b50bde4910f94fa9474c5b3e3a022d25d0b1f5bab312c88bea87147c`.

### 4.6 SD bundle

```sh
./flash/stage-sd.sh work/flash-sd
```

Copies `walksnail-open-userapp.img`, `stock-userapp-recovery.img`, `uboot0.img`,
`kernel.img`, `write-mtd.sh`, the README/commands, and a checksum file. It only
copies to a directory; it never writes a block device.

### 4.7 QEMU / firmware tests

```sh
tools/qemu/firmware-test.sh doctor
tools/qemu/firmware-test.sh setup
tools/qemu/firmware-test.sh smoke
tools/qemu/firmware-test.sh ui
tools/qemu/firmware-test.sh system 30
tools/qemu/run-artosyn.sh
```

The `-M artosyn` machine is a bring-up stub (RAM/GIC/UART); expect partial boot.
The stock kernel reaches late init; RTOS/ICC paths are blocked.

### 4.8 OTA verification and inventory

```sh
python3 tools/otra_verify.py Avatar_Gnd_39.44.18.img
python3 tools/ota_patch.py info Avatar_Gnd_39.44.18.img
python3 tools/firmware_inventory.py
```

OTRA signatures are **raw RSA** (e=65537, SHA-256 over `image[0x160:]`, no
PKCS#1 padding). `openssl dgst -verify` will fail even on a valid image; use
`otra_verify.py`.

---

## 5. Firmware facts (goggles V1)

### 5.1 Partition layout

39.44.18 layout (from the live boot log):

```text
64k romcode, 512k spl0, 512k spl1, 64k gpt, 2M factory, 3584k logo,
64k env0, 64k env1, 256k optee0, 256k optee1, 512k uboot0, 512k uboot1,
8M kernel, 64k dtb0, 64k dtb1, 13M userapp0, 13M userapp1, 15M uiapp, 6M a7_rtos
```

Absolute QSPI offsets:

| Partition | Offset | Size |
|---|---:|---:|
| `env0` | `0x6a0000` | `0x10000` |
| `uboot0` | `0x740000` | `0x80000` |
| `kernel` | `0x840000` | `0x800000` |
| `dtb0` | `0x1040000` | `0x10000` |
| `userapp0` | `0x1060000` | `0xD00000` |
| `userapp1` | `0x1D60000` | `0xD00000` |
| `uiapp` | `0x2a60000` | `0xF00000` |
| `a7_rtos` | `0x3960000` | `0x600000` |

Alpha 20.22.4 layout (single userapp, single dtb):

```text
64k romcode, 512k spl0, 512k spl1, 64k gpt, 2M factory, 3584k logo,
64k env0, 64k env1, 256k optee0, 256k optee1, 512k uboot0, 512k uboot1,
8M kernel, 64k dtb, 29824k userapp, 6M a7_rtos
```

Alpha `userapp` absolute offset `0x1050000`, length `0x1D20000`.

### 5.2 `qspi update`

`qspi update <ram_address> <absolute_flash_offset> <length>` erases in erase
blocks, writes, reads back, and compares. Offsets are **absolute**; it does not
add `0x110000`.

### 5.3 `part_info`

`part_info` is a bitmask over the partition list **excluding**
`romcode/spl0/spl1/gpt` (index 0 = `factory`). On V1 `part_info=27479`
(`0x6B57`):

- bit 11 = `userapp0` is valid and is mounted at `/local`;
- bit 12 (`userapp1`) is clear;
- bits 7 (`uboot1`) and 10 (`dtb1`) are clear.

`rcS` maps `part_info` index to `/proc/mtd` with `mtd_index = index + 5`; on V1
`userapp0` is `mtd16` / `mtdblock16`.

### 5.4 Credentials and hashes

| Build | Linux root | U-Boot |
|---|---|---|
| alpha 20.22.4 | `artosyn` | `welcome2anddy` (plaintext) |
| 23.23.4 | `$1$ShTcuFXK$…` (unknown) | `welcome2anddy` (plaintext) |
| V1 39.44.18 | `$1$ShTcuFXK$…` (unknown) | MD5 token (unknown) |
| V1 patched U-Boot | — | `welcome2anddy` |
| VTX 1S V2 | `$1$ShTcuFXK$…` (unknown) | — |

> Passwords are **lowercase exactly**. `Artosyn`/`Welcome2anddy` do not match
> the stored hash/strcmp.

### 5.5 OTA version gate

The goggles' SD updater selects `Avatar_<type>_<major>.<minor>.<patch>.img` and
parses the first three numeric fields from the **filename** for the
anti-downgrade check. Renaming the signed alpha payload to
`Avatar_Gnd_99.99.99.img` bypasses the version gate; the RSA signature still
verifies the payload. The alpha boot log used `Avatar_Gnd_99.22.4.img`.

The OTRA header's `object_version`/`depend_version` are outside the signed
region (`0x160`), but all known images use `0x1`/`0x0`; the filename is the
practical gate.

### 5.6 Boot/root behavior

- 39.44.18 OTA ships **no kernel** (`kernel upgrade=0`). The alpha kernel
  survives an alpha→39 upgrade, so root stays `artosyn`.
- The 39 OTA rewrites the GPT to the 39 layout and writes `userapp0`, `uiapp`,
  `dtb0`, `optee0`, `uboot0`, `a7_rtos`; `userapp1` and the kernel are not
  written.
- The 39 OTA replaces `uboot0` with the MD5-locked 39 build. Restore the patched
  U-Boot from Linux via `write-mtd.sh uboot0`.
- `/local` is the live userapp. `GlassesUI` runs from it; do not restart it.

---

## 6. Install / flash chains

### 6.1 Goggles V1 (the supported path)

1. Wire the 3-pin **UART0** pads (3.3 V, 115200 8N1, no flow control). The
   internal micro-USB OTG port is the RNDIS/HID link (`192.168.3.100`).
2. Flash the **signed alpha 20.22.4**, renamed to a higher filename version.
   Result: root/`artosyn`, U-Boot/`welcome2anddy`.
3. Apply the official **39.44.18** OTA. Result: 39 layout, alpha kernel,
   root/`artosyn`, U-Boot locked.
4. From the Linux root shell, write the patched `uboot0`:
   `sh /record/write-mtd.sh uboot0 uboot0.img`.
5. Power-cycle, enter U-Boot (`welcome2anddy`), write `userapp0`, `userapp1`,
   and `kernel` with `qspi update`. Reset.
6. Verify `/local/plugins/pluginctl list`; web UI at `http://192.168.3.100:8080/`;
   on-screen menu: hold **BACK**.

Full command lists and hashes: `docs/install-uart.md`, `flash/README.md`,
`docs/prebuilt.md`.

### 6.2 Alternative: plugin-only install

After step 3 (rooted 39.44.18), skip the raw writes:

```sh
sh /record/install-modmenu.sh
```

This writes `/local/plugins` and one `run.sh` hook; it does not touch the
kernel, DTB, U-Boot, RTOS, or the verified boot chain.

### 6.3 Recovery

- Bad userapp: enter the patched U-Boot and write `stock-userapp-recovery.img`
  to both userapp slots.
- Bad kernel: restore the alpha kernel or re-flash the alpha OTA.
- Bad `uboot0`: U-Boot will not come back; this is the riskiest write. Keep the
  `/record` backup and do not reboot after a readback mismatch.
- Official USB `u`-key recovery: `flash/recovery.md` Path A.

### 6.4 VTX research track

See `analysis/vtx-root.md` and `tools/vtx-*.py`, `tools/vtx-postroot.sh`.

Hard rules:

- VTX PA is damaged: **dummy load only**.
- Do not run `prpa`/OTA-prepare or blind HID flashes unsupervised; it can unmount
  `/local`/`/usrdata` and leave the VTX unusable until physical power-cycling.
- The VTX root hash is the unknown `$1$ShTcuFXK$…`; `artosyn` does not work.
- The VTX clean-system flag is `/local/sirius-clean-system-flag` or
  `/usrdata/sirius-clean-system-flag`; the button task is
  `bb_match_upgrade_key_task`.
- The `ar_fpv_upgrade` SD path has a `chmod`/`rm -rf` filename injection; it is
  documented for research, not as a production root path.

---

## 7. Docs and site workflow

- Source: `docs/*.md`, Jekyll with the `minima` theme.
- Nav: `docs/_config.yml` `header_pages`. Add every new page there.
- Internal links use `.html` (`install.html`, `prebuilt.html`) because Jekyll
  publishes `.md` as `.html`. Local filesystem checks will flag these; that is
  expected.
- Images: `docs/images/*.svg|*.png`. Keep SVGs valid XML; check with
  `python3 -c 'import xml.etree.ElementTree as ET; ET.parse("...")'`.
- After pushing, verify:
  ```sh
  curl -s -o /dev/null -w '%{http_code}\n' https://fire18parrot.github.io/Walksnail-Open/install.html
  gh run list --limit 1
  ```
  The Pages run takes ~30–90 s. A stale page still returns 200; check the file
  size or a new marker string.

### Old URL redirect

GitHub redirects renamed **repository** URLs, but not GitHub Pages. The old
site path `fire18parrot.github.io/OpenSnail/` is kept alive by a tiny companion
repo, `Fire18Parrot/OpenSnail`:

- `index.html` redirects the root.
- `install.html`, `prebuilt.html`, `research.html`, `plugin-api.html`,
  `modmenu.html`, `webui.html` are 200-status redirect stubs (meta refresh plus
  JS) so old deep links work without JavaScript.
- `404.html` catches any other subpath and rewrites it to the matching path on
  `/Walksnail-Open/`, preserving query and fragment.

That repo must be named `OpenSnail`; a Pages project site lives under
`/<repo>/`. If a new docs page is added, add a matching stub there too. Do not
delete it while old links are still in the wild. Its README and description
point at Walksnail-Open.

### Prebuilt release

- Tag: `images-39.44.18` (latest).
- Assets: userapp, kernel, uboot, stock recovery, `write-mtd.sh`,
  `SHA256SUMS.txt`, `PREBUILT-README.txt`.
- `dist/` holds the release staging copies. `*.img` is gitignored; only the
  text/script files can be committed.
- If you rebuild an image, update `dist/SHA256SUMS.txt`,
  `docs/prebuilt.md`, `flash/SHA256SUMS`, and the release assets together.
- Create/refresh with:
  ```sh
  gh release create images-39.44.18 dist/<assets> \
      --title "Prebuilt images — Goggles V1 39.44.18 + artosyn" \
      --notes-file dist/PREBUILT-README.txt --latest
  ```
  (Use `gh release upload --clobber` for replacements.)

---

## 8. Coding conventions

### Shell

- Target **busybox ash** on device. Use POSIX sh; avoid bashisms (`[[`,
  arrays, `local` is available in busybox but keep it simple).
- `set -eu` for host scripts; check root and file existence before writing.
- Quote paths. The SD mount can be `/record` or `/media/mmcblk0p1`.
- Keep scripts idempotent where possible (hook insertion, PATH edits).

### C

- The on-device binaries (`modmenu`, `webui`, `keymon`) are small musl ARM
  programs. Match the existing `Makefile` and style.
- Do not assume `/dev/fb0` format; use the existing probing code.
- Never stop/restart `GlassesUI`.

### Python

- Python 3; keep host tools dependency-light (`cryptography`, `pylibfdt`,
  `liblzo2` for OTA extraction, `jefferson` for JFFS2).
- Use `pathlib`, explicit error messages, and `--verify-only` modes for
  destructive tools.
- Firmware parsing must be bounds-checked; these files are hostile input.

### Docs

- State **confirmed** vs **inferred** where it matters.
- Include exact commands, offsets, sizes, SHA-256, and a recovery note.
- Do not claim a hardware step is verified unless it was run on hardware.

---

## 9. Common pitfalls

| Symptom | Cause / fix |
|---|---|
| `mount: /dev/mtdblock16 on /local failed` | transient at boot; wait for `/local`; do not write it from Linux |
| `plugin not found` / scripts fail | `/local/plugins` missing from `PATH`; the build script adds it |
| Web UI 404 | host side not `192.168.3.1/24`; `webui` not running; check `pluginctl list` |
| Stock keys stop working | `GlassesUI` was killed/restarted; stale UDP 6222; power-cycle |
| `qspi probe` fails | try `qspi probe 100000000 slow 4b` (39 bootcmd default) |
| Wrong `mmc 0:1` | use `mmc list` / `mmc part`; SD may be `0:2` |
| U-Boot asks for a token on stock 39 | expected; flash alpha first, or write patched `uboot0` from Linux |
| `artosyn` fails on 39/VTX | the kernel carries the unknown `$1$ShTcuFXK$…` hash; only alpha/patched kernels accept `artosyn` |
| OTA rejects an image | unsigned/modified payload; only signed OTAs pass. Raw partition writes are the alternative |
| JFFS2 image mounts but services fail | short/unpadded image merged stale nodes; use the padded `0xD00000` image |
| `openssl dgst -verify` fails on a valid OTA | OTRA uses raw RSA, no PKCS#1 padding; use `tools/otra_verify.py` |

---

## 10. Agent workflow

1. **Orient:** read this file, `analysis/README.md`, and the analysis doc for the
   subsystem you will touch. Check `git status` and `git log -5`.
2. **Do not overwrite user work.** `work/` and `dist/` may contain local
   experiments. Inspect before deleting.
3. **Experiment locally.** Put scratch output under `/tmp/opencode` or `work/`.
   Only source, docs, tools, and small text assets belong in git.
4. **Verify before claiming:**
   - shell: `sh -n script.sh`
   - Python: `python3 -m py_compile tool.py`
   - SVG: `ET.parse`
   - hashes: `sha256sum -c`
   - plugin: `tools/plugin-test.sh`
   - QEMU: `tools/qemu/firmware-test.sh smoke`
5. **Commit** with an imperative, scoped message (`flash:`, `docs:`, `tools:`).
   Include what changed and why (offsets/hashes if relevant).
6. **Push** to `main` and, for docs, verify the Pages build and the new assets.
7. **Persist findings.** Add/update `analysis/*.md` with evidence paths,
   addresses, command output, and confirmed/inferred labels.
8. **Ask before destructive/hardware actions** that the user did not explicitly
   authorize: `qspi update`/erase, OTA, `prpa`, HID flashes, mode changes,
   `saveenv`, external programmers.
9. **Never sleep or poll indefinitely.** Long hardware operations should be
   reported with the exact command and expected completion, not looped.

---

## 11. Quick reference

```sh
# repo state
git status --short && git log --oneline -5

# plugin layer
tools/plugin-test.sh
tools/plugin-test.sh --long

# build images
tools/build-userapp-image.sh Avatar_Gnd_39.44.18.img work/userapp0_walksnail-open_full.img
python3 tools/patch-kernel-root.py work/gnd2426_extracted/kernel.img work/gnd39/kernel_artosyn.img --password artosyn
python3 tools/patch_uboot_password.py work/gnd_extracted/uboot0.img welcome2anddy work/uboot0_v1_welcome2anddy.img --scheme md5

# verify
sha256sum -c flash/SHA256SUMS
python3 tools/patch-kernel-root.py --verify-only work/gnd39/kernel_artosyn.img
python3 tools/otra_verify.py Avatar_Gnd_39.44.18.img

# SD bundle
./flash/stage-sd.sh work/flash-sd

# QEMU
tools/qemu/firmware-test.sh doctor
tools/qemu/firmware-test.sh smoke

# site
curl -s -o /dev/null -w '%{http_code}\n' https://fire18parrot.github.io/Walksnail-Open/install.html
gh run list --limit 1
```

---

## 12. Known-good hashes (39.44.18 images)

| Image | SHA-256 |
|---|---|
| `work/userapp0_walksnail-open_full.img` | `3679668a2dc0b3224bc45ce2e1959ba4af24885293fe97e5915d03a8e179cf0d` |
| `work/gnd39/kernel_artosyn.img` | `9cb42d14b8cf36fad1b7e3179f287655f713779b2c82ed674843cbbc877cbff7` |
| `work/uboot0_v1_welcome2anddy.img` | `58c07b1ed04a625a9d3ec0b2d66170fb80b7a6823e4ced9a8ec258c6d7c41eef` |
| `work/userapp0_stock_padded.img` | `5fc91cf1b50bde4910f94fa9474c5b3e3a022d25d0b1f5bab312c88bea87147c` |
| `work/gnd_extracted/userapp0.img` | `43ef038c7c5ab29173cb2dad6ff5542171c072a7331ddfa7c67ab211a299a0d1` |
| `Avatar_Gnd_20.22.4.img` | `d4764052dc1d3b59193fa8c56459763672a074edd8dafd882b5fe7c54b985da7` |
| `Avatar_Gnd_39.44.18.img` | `cf503213e3aa6d66ba22dd84fb69269518def3e6d4da8c76f98d279a5c3a1723` |

Release assets and full checksums:
<https://github.com/Fire18Parrot/Walksnail-Open/releases/tag/images-39.44.18>
