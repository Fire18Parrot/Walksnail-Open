# Next goggles session: runbook

> **Archived.** This was the checklist for a session in December 2026. The sample-tap question
> it prepares for was settled later: see [`analog-iq-research.md`](analog-iq-research.md).

Everything here was prepared on the laptop (2026-12-07) so the time with the
goggles is spent only on measurements. Background: `ar8030-kinship.md`.
All steps in parts A–C are **read-only** (`/dev/mem` mapped read-only, no
register writes, no flash writes). Part D (Wi-Fi driver) loads a kernel module.

## 0. Prep on the laptop: DONE 2026-12-07

Already on the SD card (`/record` on the goggles):

| Path on goggles | What |
|---|---|
| `/record/iqprobe/bin/{iqprobe,iqgrab,iqflip}` | new tools (`iqprobe watch`, 16-reg `--state`) |
| `/record/iqprobe/iqprobe.env` | now `IQPROBE_MODE=watch` (old flip settings: `iqprobe.env.flip-bak`) |
| `/record/plugins/iqprobe.tar.gz` | repacked plugin (autostart=0); old one: `iqprobe/iqprobe-plugin-old.tar.gz` |
| `/record/usbwifi/8812au.ko` | driver, ARM_UNWIND-fixed build (see D) |
| `/record/usbwifi/bin/` | hostapd, hostapd_cli, wpa_supplicant, wpa_cli, wpa_passphrase, dnsmasq, portal |
| `/record/usbwifi/drvtest.sh` | SD-logged insmod test (also saves `/proc/kallsyms`) |
| `/record/usbwifi/usbwifi.env` | `USBWIFI_AP=0` for now + devourer lines (old file: `usbwifi.env.bak`) |
| `/record/plugins/usbwifi.tar.gz` | usbwifi plugin v0.2 (portal + AP scripts) |

If `/record/.../bin/x` gives "Permission denied" (FAT exec bit), run
`cp /record/iqprobe/bin/iqprobe /tmp/ && chmod +x /tmp/iqprobe` and use
`/tmp/iqprobe`. The usbwifi scripts do this automatically.

Have ready: an **analog 5.8 GHz VTX** with a known channel (low power / dummy
load or attenuator; it is the known test signal), and the shell helper
(`gog.sh`) for the RNDIS root shell.

## A. Confirm the LO-word decode (≈5 min, highest value per minute)

Static RE found that baseband registers `0x606800d0`–`0x606800f8` hold the
AR8003 PLL/LO words (`tools/lo_word.py`). One live check settles it:

```sh
# on the goggles, once per channel setting (change channel in the goggles menu)
for a in d0 d4 d8 dc e0 e4 e8 ec f0 f4 f8; do
  echo "0x606800$a $(busybox devmem 0x606800$a)"
done > /record/iqprobe/lo-ch1.txt; sync
```

Repeat as `lo-ch2.txt`, `lo-ch8.txt` after switching to Walksnail CH2 / CH8.
On the laptop:

```sh
python3 tools/lo_word.py dump /run/media/$USER/<SD>/iqprobe/lo-ch1.txt
python3 tools/lo_word.py bands      # expected words per channel
```

**Pass:** a word decodes to the selected channel (CH1 5660, CH2 5695, CH8 5914
MHz) and moves when you change channel. This proves we can read the radio's
tuning, and gives the exact format for any later retuning.

## B. Close the raw-I/Q question for the baseband block (≈3 min)

The old sweeps watched each word ~1 ms, 32-bit only. `iqprobe watch` watches
every word for 30 s round-robin. Goggles **searching** (no VTX linked), analog
VTX on:

```sh
B=/record/iqprobe/bin/iqprobe
for w in 32 16 8; do
  $B watch --width $w --secs 30 --out /record/iqprobe/watch-w$w-search.tsv; sync
done
```

On the laptop:

```sh
python3 tools/iqwatch_analyze.py /run/media/$USER/<SD>/iqprobe/watch-w*-search.tsv
```

- **Any `TAP?`** → go to B2.
- **None at all three widths** → the 2 KiB baseband block is closed for raw I/Q.
  Record it in `ar8030-kinship.md` §4 and move on to C.

If a width hangs the goggles: power-cycle, run the same command again. The
journal names the word that hung and it is skipped automatically.

### B2. Only if a `TAP?` appeared

```sh
$B capture 0x606804XX --width 16 --n 4194304 --out /record/iqprobe/tap.iqp; sync
```

Then `tools/iqprobe_analyze.py capture tap.iqp`. Deciding test: change the
analog VTX channel by one step. A real tap shows the carrier move in the
spectrum.

## C. Analog-band spectrum with real frequencies (≈5 min)

Energy word `0x60680528` with the LO words snapshotted per dwell. The analyzer
decodes them to MHz and converts energy to dBm with the RTOS's own formula
(`10·log10(bswap(E)) − 144`):

```sh
$B spectrum --reg 0x60680528 --dwell-ms 20 --secs 60 \
  --state 0x606800d0,0x606800d4,0x606800d8,0x606800dc,0x606800e0,0x606800e4,0x606800e8,0x606800ec,0x606800f0,0x606800f4,0x606800f8 \
  --out /record/iqprobe/spec-analog.tsv; sync
```

Laptop: `python3 tools/iqspectrum_analyze.py .../spec-analog.tsv`.
**Pass:** the bin whose LO matches the analog VTX channel stands out in dBm,
and drops when the VTX is off. That gives a working analog-channel
**energy scanner / RSSI** from the stock firmware (presence and power only:
the energy word updates at ~15–29 kHz, far too slow for video).

Optional, if the RTOS console is reachable: `bb_fs_restart` takes a channel
list in 10 MHz steps from 5000 MHz (`bb_fs_restart 3 66 77 88` = 5660, 5770,
5880). Pointing the stock sweep at analog channels makes C a channel scanner.

## D. Wi-Fi dongle track (separate; needs the dongle and the USB swap)

Driver: `/record/usbwifi/8812au.ko`, sha256 `ae3f8d5b…7f66d62c`. Qwen's
`dd5513ef…` build was **wrong for the device**: it was built with
`ARM_UNWIND=y`, so it imported `__aeabi_unwind_cpp_pr0` and had
`struct module` 0x200 / `exit`@0x1c4. Every vendor module (`arc4.ko`,
`rtc-da9063.ko`) has 0x1c0 / `exit`@0x1a8 and no `.ARM.exidx`, so the device
kernel is EABI **with ARM_UNWIND off**. The rebuild matches the vendor modules
exactly, keeps Qwen's net_device fix (`WIRELESS_EXT=y`, `NET_SWITCHDEV=n`:
flags@324 mtu@340 tx_queue_len@592), and is QEMU-retested (see
`usbwifi-driver-abi.md`, Task 5 addendum).

1. Dongle **unplugged**, on the PC link:
   `sh /record/usbwifi/drvtest.sh` → read `/record/usbwifi/drvtest.log`.
   **Pass:** `INSMOD_RC=0`, `RMMOD_RC=0`, no freeze. If it fails with
   "Unknown symbol", compare `needed-syms.txt` with `kallsyms.txt` (both on the card).
2. If it passes, `sh /record/usbwifi/drvtest.sh keep`, swap to the dongle
   (host mode, RNDIS drops), wait ~20 s, swap back and look for `wlan0` in
   `dmesg` / the log.
3. If `wlan0` appears: set `USBWIFI_AP=1` in `/record/usbwifi/usbwifi.env`, make
   sure the usbwifi plugin is v0.2 (`pluginctl scan-sd`), replug the dongle and
   look for the `AnalogAvatar-Setup` AP on a phone. Logs: `/record/usbwifi/{ap.log,apply.log,status.txt}`.

## G. Live RTOS shell (no reboot; do this before F)

Everything here runs from a goggles shell; nothing is written to flash.
1. `ar_logcat > /tmp/rtlog.txt &` (or in a second shell), then `rtcmd help` and
   `rtcmd read_reg 0x8a465748`: the log should list the commands and show
   `0x8a40f7a0`. This proves `/dev/remote_cmd` and the log path.
2. Push `work/rtos-exp/memtool/memtool` to `/usr/local/bin` (or anywhere in `PATH`).
3. Live patch smoke test: `make EX=peek live` on the laptop, push
   `rtos-sdk/build/peek.live.sh`, run it. Expect `sdk: live patch ... 2 commands`
   in the log, then `rtcmd sdk_ping` (counter 1, 2, ...) and
   `rtcmd sdk_peek 0x60680234 1` (`9551460c` on a stock boot).
   If the radio link drops or the log stops: power-cycle (RAM only).
4. `make EX=stepobs live`, push and run `stepobs.live.sh`, then for each run:
   `rtcmd sdk_obs ...`, `memtool dump 0x8e800000 0x6100 > /tmp/obsN.bin`, pull it,
   `rtos-sdk/tools/obs_report.py obsN.bin`. Order: `sdk_obs 20` (baseline),
   `sdk_obs 50 restart` (control), `sdk_obs 50 restart 0x118=0x0080183e 0x11c=0`
   (single measurement step). With a VTX on, if possible.

## F. In-RAM radio firmware experiment (no flash writes; needs a VTX)

Basis: the fpvOS devs changed AR9201 PHY settings on air with RAM-loaded
RTOS images (analysis/mh1412-artosyn-re-review.md). Our goggle RTOS has the
same setters: TX guard interval `0x8a079df4` (`0x60680004+4*user` [7:6]),
RX guard interval `0x8a079e14` (`0x60680234` [15:14]), force-rep2 `0x8a079e30`.
Images in `work/rtos-exp/` (built from `work/gnd_extracted/a7_rtos.img`):

| Image | sha256 | Change |
|---|---|---|
| `stock-repack.img` | `3f3f9b71…4bad` | none (byte-identical to stock) |
| `rxcp0.img` | `598cba87…0daf` | `0x8a079e24` `orr r0,r3,r0,lsl#14` → `mov r0,r3`: RX guard-interval selector forced to 0 (1/16) |

1. Identify the running RTOS (read-only):
   `head -c 4775052 /dev/mtdblock19 | md5sum` must equal
   `c1f2d5451be9a797beff7ef9f22044ea`. If not, stop: rebuild the patch from
   the dumped image (`cat /dev/mtdblock19 > …`) instead.
2. Find the live loader line: `grep -n boot_assist /local/shell/run.sh`, and
   note the boot path (stock flash, or our SD initrd, which already prefers
   `/mnt/sd/a7_rtos.img`). Choose a one-boot swap that needs no flash write,
   where deleting one file restores stock.
3. Loader check: boot `stock-repack.img` that way, then confirm a normal link
   and `devmem 0x60680234` = `0x9551460c`.
4. Patch check: boot `rxcp0.img`. Expect `0x60680234` = `0x9551060c`;
   the link will probably fail (receiver expects 1/16 while the VTX sends 1/8).
   If the value is unchanged, the setter isn't what programs the register on
   this path; that is still useful.
5. Revert: delete the swapped file, reboot, and check that the value is
   `0x9551460c` again.

## E. Save results before leaving

`sync`, then copy `/record/iqprobe/*` and `/record/usbwifi/*.log` off the card.
Update `ar8030-kinship.md` (§4 verdict, LO-word confirmation) with the outcome.

### Section F results (2026-12-09, goggles only, no VTX)

- Running RTOS = `/dev/mtdblock19`, md5 `c1f2d545…` (matches `work/gnd_extracted/a7_rtos.img`).
- SD is mounted after `boot_assist`, so `/local/shell/run.sh` got a one-shot hook
  (backup: `/local/shell/run.sh.pre-rtostest`, md5 `09c86d3f…`; laptop copies in
  `work/rtos-exp/`). If `SD:/rtos-test/once.img` exists it is renamed to
  `used.img`, copied to `/tmp`, and booted once; otherwise the stock partition is
  used. The hook logs to `/tmp/rtos-test.log`.
- Boot without `once.img`: stock path, registers `9551460c / 4000c044 / 0800b030`.
- Boot of `stock-repack.img`: loaded from `/tmp`, radio up, registers unchanged.
- Boot of `rxcp0.img`: radio and RPC devices up, **`0x60680234 = 0x9551060c`**
  (RX guard-interval field 1 → 0), as predicted. Link effect not tested (no VTX).
- `reboot` on these goggles powers them off; the user power-cycles by hand.
  Never trigger reboot/poweroff yourself.
