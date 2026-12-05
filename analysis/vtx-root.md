# Walksnail 1S VTX V2 root/access notes

Target: Walksnail Avatar HD 1S VTX V2 (firmware 39.44.15, damaged PA), used as
a disposable fuzzing/root target instead of the goggles.

## What the VTX is

- USB composite gadget `1d6b:0104`: RNDIS (192.168.3.100), HID, mass storage
  (the SD card, 7 GiB exFAT).
- SSH is **dropbear** on port 22. Root password hash is the old Sky default:
  `$1$ShTcuFXK$uvha4kRPm.fu7REVAQLNt1` (same as the 23.23.4/Sky kernels).
  `artosyn`/`artisan` are ruled out; not in rockyou.
- Rootfs is an LZ4/cpio initramfs inside `kernel0.img`; userapp is **ext4**
  (`work/sky394415/userapp0.img`), not JFFS2 like the goggles.
- `/factory/authorized_keys` is copied to `/root/.ssh` and dropbear restarted by
  `factory_mount.sh` — a supported root-key path if the factory partition can
  be written.

## Update paths (and why the SD attempt did nothing)

1. `/etc/poweron-upgrade.sh` scans `/media/<dev>/` for the fixed name
   `artosyn-upgrade-sirius-0.0.0.1.img`, compares versions, and uses
   `artosyn_upgrade -c` (reboot into clean system). **It is only called from
   `start_hdvr.sh` / `start_rwmdvr.sh`.** The VTX uses `gAPP=ipcamera`
   (`product_profile.sh`), so this path never runs on the VTX.
2. Clean-system mode is selected by `/usrdata/sirius-clean-system-flag` or
   `/local/sirius-clean-system-flag` (`whether-normal-system.sh`, and the VTX
   `run.sh` line 148). It mounts the SD (`enumerate_sd_mount.sh`) and runs
   `/etc/init.d/start_clean_system.sh`:
   - `cp /local/usr/bin/ar_fpv_upgrade /tmp`
   - `/tmp/ar_fpv_upgrade -r 1 -v $BOARD_VER &`
3. `ar_fpv_upgrade` scans `/media` for `Avatar_Sky_*`/`Avatar_Gnd_*` + `.img`,
   verifies/flashes the image, then runs:

   ```c
   sprintf(buf, "chmod +w %s; sync", path); system(buf);
   sprintf(buf, "rm -rf %s", path);          system(buf);
   ```

   The path contains the SD filename, so a crafted filename is a root command
   injection. The version parser only validates the first three numeric fields
   and ignores an extra `.` field; the scanner requires `Avatar_Sky_` prefix and
   `.img` suffix.
4. The clean-system flag is created by `artosyn_upgrade -c` (enter clean system)
   or by the app/OTA update. The physical button hold should create/enter that
   mode; the exact timing is still to be confirmed on hardware.

## Prepared SD card

Root of the VTX SD card:

- `artosyn-upgrade-sirius-0.0.0.1.img` — official VTX 39.44.18 (version
  trigger for `poweron-upgrade.sh`, but that path is not active on the VTX)
- `Avatar_Sky_39.44.18.;cd ..;cd ..;cd ..;cd media;cd mmcblk1p1;sh x;.img` —
  official 39.44.18 content with the injection filename (the extra `.` after
  `18` keeps the version parser happy)
- `x` — sets root's password field to the known `artosyn` hash in `/etc/passwd`
  and `sleep 600` to hold the updater, then syncs
- `fpv_factory_upgrade_mode.txt` — factory-mode marker

Result of a normal power cycle: **card untouched**, VTX still 39.44.15, SSH
still rejects. The updater never ran.

## Next steps

1. **Button/clean-system**: power the VTX off, hold the update/bind button,
   apply power, keep holding 8-10 s, release. If it enters clean system, the
   SD is mounted and `ar_fpv_upgrade` runs the prepared injection; then SSH
   `root` / `artosyn` before the `sleep 600` expires.
2. If that does not work, try the app/OTA path (goggles or Walksnail app) or
   the USB HID control channel to set the clean-system flag.
3. Meanwhile: md5crypt cracking (`hashcat -m 500`) on the RTX 2060, plus
   targeted firmware-word and mask attacks; the hash is a fixed vendor default,
   not per-device.
4. With root (via injection or cracked password), back up the VTX RTOS/factory
   partitions, then proceed with baseband fuzzing.

## Button / clean-system handler

`/usr/bin/bb_match` contains the physical-button logic:

- `bb_match_key_init`, `bb_match_key_read`, `bb_match_upgrade_key_task`
- `/local/sirius-clean-system-flag`, `/local/fileflag_ignore_upgrade_ver`
- `sync`, `/etc/init.d/arcastpro_restart.sh`
- `reboot for try only upgrade ar92!`, `rsv file fail, cannot upgrade`

Vendor procedure (Walksnail/Caddx): put the firmware file at the SD root, power
the VTX, then **hold the button for 8 seconds until the green blinking LED goes
out**; release. The LED flashes red while updating. The hold is what creates the
clean-system flag/reboot; the clean-system `run.sh` then mounts `/media` and
runs `ar_fpv_upgrade`, which processes `Avatar_Sky_*` + `.img` and reaches the
vulnerable `chmod/rm -rf` cleanup.

The earlier attempt held the button after boot and the card stayed untouched,
so the hold did not reach `bb_match_upgrade_key_task` (wrong state/timing or the
finicky cable). Retry with the LED sequence above.

## Password cracking

The root hash is the fixed vendor default, not per-device. On the RTX 2060:

- `hashcat -m 500` benchmark: ~6-10 MH/s md5crypt
- rockyou (14.3M): no hit
- targeted firmware-word list + best66, rockyou + best66, digits/lowercase
  masks: running in the background

If it cracks, SSH `root` / password works immediately; no button needed.

## HID / clean-system fallback

`run.sh` line 404 starts `/local/usr/bin/test_hid_service`. Its HID descriptor
(vendor page, no report ID) is:

```
input : Report Size 64 bits x Count 64 = 512 bytes
output: Report Size 128 bits x Count 64 = 1024 bytes
```

The service compares the first 4 bytes of an output report to **`hert`** and
uses the next 4 bytes as a little-endian subcommand. Subcommand **4** executes:

```sh
touch /factory/sirius-clean-system-flag
```

`/factory` is the factory partition; the VTX `run.sh`/`whether-normal-system.sh`
checks `/local` or `/usrdata`, so the button path (which touches `/local`) is
the reliable one. The HID path is the app/factory OTA route.

Host-side fallback: `tools/vtx-hid-clean.py` finds the `Artosyn Sirius` hidraw
node and sends `hert` + 4 in 1024/512/64/8-byte reports. It must run as root
(the hidraw node is `root:root 600`):

```sh
sudo python3 tools/vtx-hid-clean.py
```

`clean-system-enter.sh` shows the canonical flag/reboot path:

```sh
touch /usrdata/sirius-clean-system-flag
sync
/local/usr/bin/ar_wdt_service -t 0
```

The button (`bb_match_upgrade_key_task`) touches `/local/sirius-clean-system-flag`
instead; both are checked by `whether-normal-system.sh`.

## HID protocol details (unresolved)

`test_hid_service` reads `/dev/hidg0` into a 1024-byte buffer (memset 0x5a) and
dispatches messages. Its parser checks a **260-byte (0x104)** message:

- `ucmd` (0x5d714) is the **response** command: payload is checked for
  `cammend fail!` / `command success!`.
- `hert`, `prpa`, `upgd` are the request/heartbeat/upgrade names.
- `hert` has a separate 8-byte callback (`len == 8`, 4-byte command + 4-byte
  subcommand; subcommand 4 touches `/factory/sirius-clean-system-flag`).
- `prpa` runs `/tmp/ota-prepare.sh` (kill apps, umount `/local`/`/usrdata`).
- `upgd` receives an image and calls `ar_flash_program`; the HID service may not
  verify the OTA RSA signature (the app does).

Experiments: 8/64/512/1024-byte `hert`+4 reports and 1024-byte `ucmd`+
`touch /usrdata/sirius-clean-system-flag` variants produced no HID response and
no VTX state change. The exact request framing (message header, chunk offsets,
handshake/`sub_proto`) is still unknown; do not blind-flash with `upgd` until it
is reconstructed.

## Overnight status

- RTX 2060 hashcat masks: 8 lowercase, then 6 alphanumeric (`?l?u?d`), running.
- No public crack for `$1$ShTcuFXK$uvha4kRPm.fu7REVAQLNt1`.
- VTX still at 39.44.15; SD card untouched; SSH password unknown.
- Next physical attempt: hold the VTX button during power-up for ~8 s until the
  green LED goes out (the earlier attempt likely did not enter clean system).

## Reconstructed HID OTA framing (do not run unsupervised)

The service's messages are length-checked individually:

| Message | Length | Layout |
|---|---:|---|
| `upgd` start | 8 | `upgd` + u32 total_len |
| `prpa` | 8 | `prpa` + u32 (0) → `/tmp/ota-prepare.sh` |
| `file` chunk | 264 (0x108) | `file` + u32 len + name + data; writes `/tmp/<name>` |
| `ucmd` response | 260 (0x104) | `ucmd` + 256-byte response (`cammend fail!` / `command success!`) |
| `hert` | 8 | `hert` + u32 subcommand; 4 = touch `/factory/sirius-clean-system-flag` |

The outer HID framing is likely a 4-byte little-endian length before each
message; the 1024-byte output report can carry one or more messages.

`prpa` runs `/tmp/ota-prepare.sh`, which kills `boot_assist`, `logd`,
`ar_dsp_alg`, `dbus`, etc. and **unmounts `/local` and `/usrdata`**. That means a
wrong or interrupted sequence can leave the VTX without its app/network until a
power cycle. Do not start an OTA/flash while nobody can power-cycle the unit.

Supervised plan when the VTX owner is present:

1. Back up the official `Avatar_Sky_39.44.18.img` and patch the kernel root hash
   with `tools/patch-kernel-root.py` (same md5crypt patch used for the goggles).
2. Send `prpa`, `upgd` (total_len), then `file` chunks of the patched image.
3. Let the service call `ar_flash_program`; it may not verify the OTA RSA.
4. If it bricks, recover via the VTX USB/UART boot path.

Until then, the only safe autonomous path is the password crack.
