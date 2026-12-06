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

## Is there a goggles -> VTX command channel? (checked, ruled out at the userspace level)

Investigated whether the paired **goggles** could be used to push an
"unintended instruction" (reset-root-password file, forced upgrade, etc.) to
the VTX over the digital RF link, as an alternative to local SD/HID/button
access. Findings, from static analysis of the goggles' own `userapp`
(`work/fs/userapp`, V1 Gnd firmware — same Artosyn SDK family as the VTX):

- `test_hid_service` (present on **both** goggles and VTX, started by both
  `run.sh`s) contains C++ classes `ARRemoteUpgradeSink`, `ARHeartbeatSink`,
  `ARRecvMsgSink` (symbols confirmed via `objdump -T`/`nm`-style disasm).
  `ARRemoteUpgradeSink` connects out over **TCP to `127.0.0.1:3500`**
  (confirmed: the literal string `127.0.0.1` is in the binary, and the
  `connect()` call target is built from it, not from a configurable/remote
  address). That means it is **local loopback IPC only** — it is how
  `test_hid_service`'s `upgd`/`prpa`/`file`/`ucmd` HID commands (already
  documented above) get relayed to the local flashing logic, not a channel
  that reaches the other paired device over the air.
- No string or symbol suggesting a remote/air firmware-push protocol
  (`vtx_upgrade`, `air_update`, `remote_fw`, etc.) was found in the goggles'
  userapp binaries or libraries searched so far (`libartosyn.so`,
  `librsface.so`, all `usr/bin/*`).
- The only RF-adjacent string of note is the SSDP multicast address
  `239.255.255.250` in `test_hid_service` — looks like generic UPnP
  discovery (e.g. for a phone/app on the same LAN), unrelated to the
  goggles<->VTX video/telemetry link.
- Conclusion: a scriptable goggles -> VTX command channel, if one exists at
  all, would live in the baseband/RTOS link layer (`a7_rtos`), not in any
  userspace service reachable by editing goggles files. That is a much
  bigger, uncertain RE project (live RF capture + correlation with
  `a7_rtos.bin`), not a quick win. **Not pursued further**; the SD/HID/button
  paths above remain the practical routes to VTX root.

## `bb_match_upgrade_key_task` fully decoded (from the goggles' copy of `bb_match`)

The goggles' `userapp` ships the **same `bb_match` binary** (byte-for-byte
same build family) at `work/fs/userapp/usr/bin/bb_match` — it doesn't need to
be pulled from the VTX's (unmounted, ext4) `userapp0.img`. Disassembled with
`arm-linux-musleabihf-objdump -d -M force-thumb` (Thumb-2, per AGENTS.md).

Button GPIO and polarity (from `bb_match_key_init`/`bb_match_key_read`,
`0x161b4`/`0x16280`): the code builds the sysfs path by string concatenation
(`sprintf("%s%s%s", "/sys/class/gpio/gpio", "39", "/direction")`) — **GPIO
39**, exported once at startup, read as `/sys/class/gpio/gpio39/value`.
`bb_match_key_read()` returns 1 when the value reads `"0"` (pressed,
active-low) and 0 when it reads `"1"` (released).

`bb_match_upgrade_key_task` (`0x1747c`, called on a poll loop — caller/period
not yet traced) state machine, using two globals: a millisecond timestamp
`g_press_start_us` (0x2ee98, actually **milliseconds**: `tv_sec*1000 +
tv_usec/1000` via a reciprocal-multiply divide, not microseconds despned the
name) and a poll counter `g_press_count` (0x2ee94):

- **Key read returns 1 (pressed):** if this is the first poll where it reads
  pressed (`g_press_count == 0`), latch `gettimeofday()` into
  `g_press_start_us`. Always increment `g_press_count`, then fall through to
  the count check below **without** resetting anything.
- **Key read returns 0 (released):**
  - if `g_press_count == 0` (wasn't pressed before either): reset and return,
    no-op.
  - else (was pressed, now released): compute `elapsed_ms = now_ms -
    g_press_start_us`. If `elapsed_ms < 8000` → **too short, reset, no
    action** (this is the exact 8-second vendor threshold, confirmed in code,
    not just the vendor doc). If `elapsed_ms >= 8000` and a busy-guard
    (`bb_match_task+0xc18`, not yet named) says we're not already mid-action
    → fire the **upgrade trigger** (below), then reset `g_press_count`.
- **Fallback while still held:** after the trigger-or-reset above, there's a
  second check: if `g_press_count > 39` (i.e. the button has been read as
  pressed on more than 40 consecutive polls, *without waiting for release*)
  and the busy-guard allows it, fire the **same upgrade trigger** anyway.
  This means a hold that's never released still eventually fires once the
  poll count passes 40 — a safety net, not a second gesture.

**Upgrade trigger**, identical in both the release-path and the fallback-path
(both printf-message variants funnel into the same actions): set a busy
flag, `pthread_create()` a thread, call `fpv_rsv_updatafile()` (not yet
decoded — likely reserves/validates partitions before marking them
updatable; its return value only changes which message is printed, **not**
whether the flag gets written), then unconditionally:
  1. `open("/local/sirius-clean-system-flag", O_WRONLY|O_CREAT, 0644)`,
     write `"1"`, close.
  2. `open("/local/fileflag_ignore_upgrade_ver", O_WRONLY|O_CREAT, 0644)`,
     write `"1"`, close.
  3. `system("sync")`.
  4. `system("/etc/init.d/arcastpro_restart.sh")`.
  5. `sleep(2)`, clear the busy flag.

So the code path is exactly what the vendor doc describes (8 s hold -> clean
system flag -> app restart, which re-enters `run.sh`'s clean-system check and
runs `ar_fpv_upgrade`) — **if** `bb_match_key_read()` is actually sampling the
right pin. GPIO 128/137 (seen elsewhere in `bb_match_task`, in `echo ... >
/sys/class/gpio/gpioNNN/value` shell snippets) are **LED** control, not the
button; don't confuse them with GPIO 39.

**Open question / likely cause of the two failed physical attempts:** GPIO
numbers are compiled in as literal strings in this binary, not passed as an
argument or read from a device-tree/config file at runtime (`bb_match_key_init`
takes no parameters). If the VTX ships its own build of `bb_match` with a
*different* literal GPIO number for its physical bind/update button (very
plausible per AGENTS.md's "don't assume identical SoCs imply identical board
configs" — V1 goggles and the 1S VTX V2 are different boards), then holding
the real button for however long simply never toggles GPIO 39 on the VTX, and
`g_press_count` never advances, regardless of hold time. This fully explains
"card untouched, device did reboot" without needing to assume wrong timing.

**Next step to resolve this** (needs either VTX root, or the VTX's own
`userapp0.img` extracted/mounted — not yet done, it's ext4 and wasn't
reachable without root): pull the VTX's own `bb_match` and diff the GPIO
literal the same way (`strings -t x`, look right before the
`/sys/class/gpio/gpio` literal for a short 2-4 byte numeric string), or once
SSH works, `cat /sys/class/gpio/gpio39/value` live while someone holds the
physical button, to see directly whether that pin ever toggles.

## TCP:1234 (`ar_dbg_service`) — protocol and reachable surface

Confirmed live (via `walksnail-handoff/scratch/dbgprobe2.py`), unauthenticated,
reachable at `192.168.3.100:1234` the moment the USB RNDIS gadget interface
has an IP in `192.168.3.0/24` (host side: `sudo ip addr add 192.168.3.1/24
dev <gadget-iface>`; the gadget re-enumerates as a new USB device number on
cable reseat/reconnect, which drops the host-side IP and needs reassigning).

- 13-byte request header: `FF 5A <byte2> <type, must be 2> <byte4-5> <u32 len>
  <byte10> <u16 checksum>`. Checksum = `sum(body) & 0xFFFF`.
- Live-confirmed commands: `0x61` get_sw_ver (returns `39.44.18`), `0x64`
  get_chip_id.
- `dbg_handle_bb` also exposes `ar_bb_rpc_l2r_msg` (baseband passthrough) —
  not yet exercised live; potential next avenue since it's unauthenticated.
- **`dbg_handle_reg` (raw `/dev/mem` R/W) is dead code**: no callers or
  function-pointer references found in the disassembly. Not a usable
  primitive.

## MSP over UART (`fpv_sky_service`) — RX/dispatch map and WRITE_STRING result

`fpv_sky_service` opens `/dev/ttyS1` (VTX side) / `/dev/ttyUSB0` (host, CH340)
at `B115200 CS8 CLOCAL CREAD`, running a near-direct Betaflight MSP/OSD
protocol.

**Thread entry points:**
- `bf_uart_osd_rx_thread` (`0x18350`): `read()`s 256 bytes at a time, feeds
  each byte to `mspSerialPush`.
- `bf_uart_osd_tx_thread` (`0x1873c`).
- `bb_trans_thread` (`0x1b6e4`), `lowpower_thread` (`0x1ba4c`),
  `fpv_grd_send_bb_msg_thread` (`0x1e7fc`), `main_fpv_osd` (`0x19514`).

**Parser (`mspSerialPush`, `0x15c10`/`0x15c60`):** standard MSP v1/v2-style
state machine. Header `$`, then `M`/`X`, then direction byte (`<`=0x3c or
`>`=0x3e) stored at `struct+8`. Size byte checked against **0xC0 (192)**;
anything larger is rejected (silently from the wire's point of view — the
rejection `printf` goes to the VTX's own stdout/log, not back over the UART,
so it is **not observable without root**). Checksum: XOR for v1,
`crc8_dvb_s2` for v2.

**Dispatch:** the RX thread calls dispatcher `0x180a0` with
`r1 = 0x16469` (Thumb-bit address of `mspFcProcessReply`), via `blx r3` at
`0x180dc`. Only direction `>` (0x3e) reaches this dispatch; `<` (0x3c) takes
an error/print branch at `0x185ee` and is never dispatched. (This corrects an
earlier, wrong conclusion that `mspFcProcessReply` was dead code — it is
reached through a function pointer built with `movw`/`movt`, which a literal
`bl`/4-byte-literal search misses.)

**`mspFcProcessReply` (`0x16468`) is a big switch on the outer MSP command
number** (`struct+8`'s sibling field holding the cmd byte), with
`MSP_DISPLAYPORT` = 182/0xB6 landing at `0x16532`. Inside, it switches again
on a sub-command byte read via `sbufReadU8`: sub-cmds 0/1/2 just set a status
field and return; **sub-cmd 3 (WRITE_STRING)** is the interesting path
(`0x1658a`):

```
remaining = sbufBytesRemaining() + 1        ; (uxtb, so remaining is a u8+1, no 255-wrap reachable — the ≤192 frame cap means remaining ≤ ~188 here anyway)
if (write_offset[+0x34ad8] + remaining > buffer_capacity[+0x34ad4] - 16):
    return                                   ; <-- 0x165c8: bgt.w to the function epilogue, no copy happens
read row, col, attr (3 more sbufReadU8 calls)
... table-driven memmove of the text into the buffer at the tracked offset ...
```

**This is a real bounds check**, not absent. It gates on
`offset + remaining_len + 1` against `buffer_capacity - 16` *before* any
`memmove`, and bails to the function's shared epilogue (a plain early return,
confirmed at `0x17e5a`/`0x17e5c` — just `nop; pop; bx lr`) when the write
would exceed capacity. This **corrects §3.1 above**, which read the
`memmove` itself but missed this preceding compare-and-branch.

**Live test result (confirmed on hardware, this session):** sent a single
in-bounds (192B) `>` WRITE_STRING, a single over-cap (193B) `>` WRITE_STRING,
then 35 more in-bounds 192B `>` WRITE_STRING frames in escalating batches
(5, 10, 20 — 6580 cumulative payload bytes, well past the ~5320B gap to
`fpv_sky_bb_handle` that made this an attractive target). Heartbeat rate
(the only observable health signal — SSH/TCP:1234/USB gadget are separate
processes and don't reflect `fpv_sky_service`'s state) stayed at ~49-53
frames/s throughout and after, with no stall. **No crash, no corruption
observed.** This is consistent with the bounds check above actually working:
either each `MSP_DISPLAYPORT` "session" resets `write_offset` on its own
(§3.3's open question — now moot either way) or the check simply holds at
every step regardless.

**Conclusion: the WRITE_STRING overflow hypothesis, as framed (chunked
≤192-byte MSP frames over the UART), is ruled out.** The parser's own 192-byte
frame cap prevents ever presenting `sbufBytesRemaining()` large enough to
matter, and the explicit bounds check closes the only path that looked
promising. This avenue is closed; do not re-attempt it hoping for a different
offset/accumulation behavior — the check is unconditional on every sub-cmd-3
call. A fresh attack surface would need either a different sub-command/outer
command in this same switch (several in the `0x164a0`-`0x16524` dispatch
table haven't been examined), or a different transport entirely (e.g.
`dbg_handle_bb`/`ar_bb_rpc_l2r_msg` over TCP:1234, unauthenticated and not yet
exercised).

Tooling note: `walksnail-handoff/scratch/msp_tool.py`'s `msp_frame()` now
takes a `direction=b'<'|b'>'` parameter (previously hardcoded to `<`, which
is the one direction that's never even dispatched — this fully explains the
earlier null result reported in §3.2/old notes). `displayport_write_string()`
now defaults to `>`.

## `dbg_handle_reg` is NOT dead code — correction, and it's a live /dev/mem R/W primitive

This corrects the "no callers or function-pointer references were found"
claim above (§3.1 / the TCP:1234 section). That search missed the real
top-level dispatcher: a 4th, unnamed function in `ar_dbg_service` (binary
`work/fs_sky/userapp/usr/bin/ar_dbg_service`, confirmed Thumb-2 via
`arm-linux-musleabihf-objdump -d -M force-thumb`) that TCP:1234's connection
handler calls into. It reads byte 3 of the 13-byte request header (the
"type" field) and uses a **4-entry jump table** (`adr r2, <table>; ldr.w pc,
[r2, r3, lsl #2]`, table at a fixed offset right after the `cmp r3,#3; bhi
<invalid>` bounds check):

| `type` byte | Target |
|---:|---|
| 0 | `dbg_handle_sys` |
| 1 | **`dbg_handle_reg`** |
| 2 | `dbg_handle_bb` (confirmed live: `get_sw_ver`=0x61, `get_chip_id`=0x64, `get_pn`=0x60, `ar_bb_msg_dispose`=0x38, `write_sn`=0xe0, `read_tr_num`=0xe3, `mp_sys_get_sd_status`=0x50, `mp_sys_get_uarts_test_status`=0x51, and more unexamined: 0x52, 0xe2, 0x2d, 0x25) |
| 3 | `dbg_handle_cam_tuning` |

So `dbg_handle_reg` is reachable at `type=1`, called with a plain `bl` — not
even hidden behind a function pointer. Previously documenting this as dead
code was a search-scope error (the dispatcher has no exported symbol, so a
naive xref search on the function's own name/symbol found nothing).

**`dbg_handle_reg`'s own first byte of its request body selects read (0) vs
write (2)**, dispatching to two more unnamed static functions:

- **Read** (`0x15600`): `open("/dev/mem", O_RDWR|O_SYNC)`, then for each
  requested address: page-align it (`addr & ~0xfff`), `mmap(NULL, 0x1000,
  PROT_READ|PROT_WRITE, MAP_SHARED, fd, page_addr)`, read the 32-bit word at
  `addr & 0xfff`, `munmap`, repeat. Two sub-modes selected by the request's
  second byte: `0` = a list of discrete `(addr, value)` pairs (each 8 bytes,
  count derived from the request length); `1` = one base address + a u16
  count, reading that many consecutive 32-bit words. Results are returned to
  the client via `client_send_ack`.
- **Write** (`0x157f0`): mirror image — same `open`/page-align/`mmap` (prot
  still `PROT_READ|PROT_WRITE`), but stores the client-supplied 32-bit value
  into the mapped page before `munmap`. Same two sub-modes (discrete pairs /
  contiguous block, selected by the request's second byte).

**This is confirmed by static analysis to be a genuine, unauthenticated,
network-reachable arbitrary physical-memory read/write primitive**, gated
only by whatever privilege `ar_dbg_service` itself runs with (opening
`/dev/mem` for R/W requires root, so the service is already running as
root). This is a materially stronger primitive than anything else
documented in this file, and makes the SD-card injection / HID / button
GPIO avenues unnecessary in principle.

### Live test (this session) — VTX stopped responding; cause not yet confirmed

Request format used: 13-byte header (`FF 5A 00 <type=1> 00 00 <u32 len LE>
00 <u16 checksum LE>`) + 8-byte body (`byte0=0` read, `byte1=1` contiguous
mode, `bytes2-5` = u32 LE physical base address, `bytes6-7` = u16 LE word
count). Sanity-checked first with the already-known-good `get_sw_ver`
(type=2), which worked normally.

1. `read_mem(0x00000000, 1)` — **TCP timeout, no response at all.** Consistent
   with the disassembly's error path: if `mmap()` on the requested page
   fails, the function returns an error code without ever calling
   `client_send_ack`, so nothing is sent back. Plausible: physical page 0 is
   commonly blocked (`CONFIG_STRICT_DEVMEM`-style restriction) or simply
   unbacked.
2. Tried three more addresses derived from the kernel uImage header
   (`work/sky394418/kernel0.img`: `Load Address: 0x83000000, Entry Point:
   0x83000000`, implying a DRAM base around `0x80000000`):
   `0x80000000`, `0x83000000`, `0x90000000`. **All three failed at the TCP
   `connect()` stage itself** (not just a timeout waiting for a reply) —
   the service, or the whole device, stopped accepting connections.
3. Checked the UART heartbeat (`/dev/ttyUSB0`, independent of the USB
   gadget/TCP path) immediately after: it was **mid-stream when it stopped**
   — 8 `$M` frames arrived in the first ~0.1s of a 5s capture window, then
   complete silence for the rest of it (not 0 frames from the start, which
   would look more like "already dead before this capture began").
4. A second heartbeat capture ~5s later: **0 bytes, 0 frames.** The USB
   composite gadget (`1d6b:0104`, carrying both the RNDIS/TCP path and the
   mass-storage path) had also disappeared from `lsusb` by this point. The
   CH340 UART-to-USB *bridge chip* (`1a86:7523`) was still enumerated, but
   that's a separate host-side chip and says nothing about the VTX's own
   state.

**This is not clearly the known finicky-cable disconnect** (which has
previously only affected the RNDIS interface's host-side IP, not caused a
mid-capture UART heartbeat stop). The timing — heartbeat running, then
stopping within seconds of the `0x80000000`/`0x83000000`/`0x90000000` reads —
is suspicious for an actual crash or hang (e.g. an external/bus abort on an
address that doesn't resolve to backed DRAM or is otherwise unsafe to access
this way, escalating past what the kernel's fault handler recovers from, or
a watchdog reset that's now stuck). **It could also still be the cable** —
no way to distinguish the two from software alone once the device has gone
fully silent on both the UART and the USB gadget.

**Stopped all further live `dbg_handle_reg` testing at this point.** No
writes were ever attempted (every test above was read-only, 1 word). Needs
a physical check (cable seating, and if that doesn't restore it, a power
cycle) before any further live work on this primitive. If a power cycle
clears it, that leans toward crash/hang rather than cable fault (a cable
fault would be unaffected by power-cycling the VTX itself). If a power
cycle does *not* clear it, check the cable/connections first before assuming
anything worse — do not conclude the unit is bricked from software symptoms
alone.

### Update: power cycle restored the VTX; the crash was very likely the cable, not the reads

After a physical power cycle, the VTX came back fully healthy: 0% ping loss,
TCP:1234 and SSH:22 both open, UART heartbeat back to ~50 fps. Re-tested
each of the three previously-untested addresses **one at a time**, checking
the heartbeat immediately before and after each:

- `0x80000000`: 14-byte reply, heartbeat unaffected.
- `0x83000000`: 14-byte reply, heartbeat unaffected.
- `0x90000000`: 14-byte reply, heartbeat unaffected.

All three are individually safe to read. This means the earlier incident
almost certainly **was** the known finicky-cable disconnect coinciding with
the test, not something triggered by the reads themselves — no single
address reproduces it in isolation.

### Correction: the read path does not actually return memory contents

Comparing the three 14-byte replies above
(`ff5a0001<seq:u16><len=1:u32><hdrchk><datachk?><data>`) byte-by-byte: the
only bytes that differ between them are a global sequence counter
(`0x2a8ba8`, incremented on every `client_send_ack` call) and its
dependent checksum byte. **The 1-byte data body is always `0x01`, regardless
of which address was read.** Tracing `client_send_ack`'s caller inside the
read handler (`0x15600`) confirms why: after the mmap-and-read loop
completes (for *either* sub-mode), the success path at `0x15798` writes a
**literal constant `1`** into a 1-byte local buffer and sends *that* —
the actual word(s) read from `/dev/mem` are computed (used only to decide
mmap succeeded) and then **discarded**, never placed in the response.

**Practical effect: `dbg_handle_reg`'s read sub-command cannot be used to
exfiltrate memory contents over the network as implemented** — it's only
useful as an oracle for "is this physical address mappable" (a reply means
yes; a timeout means `mmap()` failed, e.g. for address `0x0`). The **write**
sub-command has no equivalent limitation — it has no data to report back
either way, so it remains the real, actionable primitive: unauthenticated,
network-reachable, arbitrary physical-memory write. Not yet tested live
(no write has been attempted against the device at any point in this
file's testing).

## GPIO controller physical base addresses (confirmed from an actual DTS)

`work/opencode-scratch/out.dts` (a previously-decompiled device tree,
`compatible = "artosyn,sirius-demo", "artosyn,sirius-9201-smart-usbcam"` —
"smart-usbcam" strongly suggests this is the VTX's own DTB, not the
goggles') independently confirms `memory@80000000 { reg = <0x80000000
0x40000000>; }` — DRAM base `0x80000000`, size 1 GiB. This matches, exactly,
the address we already live-confirmed as safely readable above — good
cross-check between two independent sources (live hardware test and static
DTS extraction).

Same file gives the GPIO controllers: five Synopsys DesignWare APB GPIO
blocks (`compatible = "snps,dw-apb-gpio"`), each 0x20000 (128 KiB) and
split into 4 ports of 8 GPIOs (`snps,nr-gpios = <0x08>` per
`gpio-controller@N`), giving 32 GPIOs per bank, numbered sequentially:

| Bank | Base | GPIO range |
|---|---|---|
| 0 | `0x40400000` | 0–31 |
| 1 | `0x40420000` | 32–63 |
| 2 | `0x40440000` | 64–95 |
| 3 | `0x40460000` | 96–127 |
| 4 | `0x40480000` | 128–159 |

**GPIO 39** (the button pin `bb_match_key_init`/`bb_match_key_read` poll,
per the earlier section on `bb_match_upgrade_key_task`) falls in **bank 1**
(`0x40420000`), local offset `39-32=7`, which is **port A, bit 7**
(`gpio-controller@0` within that bank). Standard Synopsys DW APB GPIO
register layout (bank-relative offsets): `SWPORTA_DR`=0x00 (output data),
`SWPORTA_DDR`=0x04 (direction, 1=output), `EXT_PORTA`=0x50 (actual pin
level, read side). So GPIO39's pin level register is `0x40420050`, bit 7;
its direction register is `0x40420004`, bit 7; its output-drive register
(only effective when direction=output) is `0x40420000`, bit 7.

**Not yet attempted live, and here's why:** writing a single bit safely
requires a *read-modify-write* — read the current 32-bit register value,
flip bit 7, write it back — to avoid clobbering the other 7 pins sharing
that port's register (bits 0-6, whatever they're wired to). But the
`dbg_handle_reg` read sub-command **discards the actual value it reads**
(see above), so there's no way to fetch the current register contents
over this channel before writing. A blind write of a guessed 32-bit value
to `SWPORTA_DDR`/`SWPORTA_DR` at bank 1 risks changing the direction/output
state of GPIO32-38 as a side effect, not just GPIO39. Low severity (these
are just other digital I/O pins, not flash/storage), but real, and worth
flagging before doing it rather than after.

### Live write test (this session): primitive works, button emulation did not

Sequence sent (owner authorized, accepting the collateral-bit risk above):

1. `WRITE 0x40420004 = 0x00000080` (`SWPORTA_DDR`, bit7=output). The reply
   to this (and every write below) was a **27-byte ack**, richer than the
   read path's fixed 1-byte ack — worth noting but **not** reliably
   decoded: a field that looked like it might be "the previous register
   value" (`0x60`) turned out **identical across two different writes to
   two different addresses**, so it's far more likely a fixed/constant
   protocol field (or an uninitialized stack value) than a genuine
   readback. Do not treat it as a working read-back channel without
   further verification.
2. Out of caution for the possible (but unconfirmed) old-value `0x60`,
   corrected to `WRITE 0x40420004 = 0x000000e0` (preserve bits 5-6, set
   bit7) before continuing.
3. `WRITE 0x40420000 = 0x00000000` (`SWPORTA_DR`, drive all of port A low,
   including bit7/GPIO39 — active-low "pressed").
4. Held ~9s (past the confirmed 8000ms threshold in
   `bb_match_upgrade_key_task`). Heartbeat and ping both stayed healthy
   throughout the hold.
5. `WRITE 0x40420004 = 0x00000060` (restore direction to the assumed
   original, releasing the override — bit7 back to input).

**No crash at any point** — heartbeat stayed ~51 fps and ping worked
throughout steps 1-5. Shortly after release, the VTX's USB mass-storage
gadget function (`File-Stor Gadget`, 7 GiB exFAT, matching the storage
chip described in §1) became visible to the host for the first time this
session, and TCP:1234/SSH/ping all dropped briefly before a full USB
re-enumeration — but **the UART heartbeat never interrupted during this**,
so it was a USB-level re-enumeration, not a crash or reboot. Host-side IP
had to be reassigned afterward (routine after any gadget re-enumeration;
see §"finicky cable").

**Mounted the storage chip read-only afterward to check for effect:**
the prepared SD-injection files from the earlier (pre-this-session) setup
(`Avatar_Sky_39.44.19.;cd ..;...;sh x;.img`, `x`, `fpv_factory_upgrade_mode.txt`)
are all still present, **unmodified, with their original timestamps**.
`ar_fpv_upgrade`'s own cleanup (`chmod +w; sync; rm -rf` on the matched
image) never ran — if it had, that file would be gone. `Avatar_version.txt`
on the chip still reads `39.44.18`, and `get_sw_ver` still reports
`39.44.18` live, confirming no upgrade/clean-system flow actually executed.

**Conclusion: the write primitive itself works (acks received, no crash,
full recovery), but this specific GPIO39 button-emulation attempt did not
demonstrably trigger clean-system mode.** The mass-storage gadget
appearing was most likely incidental (the same finicky-cable-driven
re-enumeration seen earlier in this file, or a side effect of some other
part of the write sequence), not evidence of a successful trigger. This is
consistent with — and does not resolve — the standing open question in
the `bb_match_upgrade_key_task` section above: **GPIO39 may simply be the
wrong pin for this specific VTX board** (the number was taken from the
goggles' copy of `bb_match`, never confirmed against the VTX's own copy).
Next step to actually resolve this remains what was already written there:
pull the VTX's own `bb_match` (needs root, or the VTX's own mounted
`userapp0.img`) and diff the GPIO literal against the goggles' copy, rather
than keep guessing GPIO numbers blind over this primitive.

### Follow-up: the write sequence did have a real, visible effect — LED went solid, device needed a power cycle

Shortly after the sequence above (and after the mass-storage gadget
re-enumeration settled), the owner observed the VTX's status LED **stop
blinking and go solid green** — a real, physical state change, not
something visible from software alone. A follow-up health check at that
point showed the UART heartbeat had also degraded (7 frames then total
silence for the rest of a 5s window) and ping/TCP:1234/SSH were all down.
This is the same "ran, then stopped mid-capture" signature as the earlier
cable-adjacent incident, but this time it did not recover on its own.

**A power cycle (by the owner) fully recovered it**: heartbeat back to
~51 fps, ping/TCP:1234/SSH all responding, `get_sw_ver` still `39.44.18`.
So nothing was bricked, but this confirms the write sequence (most likely
the `SWPORTA_DR` write driving all of port A low, bits 5-6 included) did
put the device into a stuck/hung state that the UART heartbeat alone
didn't catch until the owner's visual report — **the heartbeat is not a
fully reliable crash signal on its own; it can keep running briefly or
intermittently into a state that is actually already failing.** Treat any
future write to this port (or any GPIO bank) as needing a visual/physical
check from the owner, not just a heartbeat poll, before concluding it's
safe.

This also means bits 5-6 of bank-1 port A (whatever they actually control)
are now a higher-confidence suspect for "LED or other visible indicator,"
on top of the already-known GPIO128/137 LED pins in bank 4. Not confirmed
which specific bit caused the stuck LED — the sequence touched bits 5, 6,
and 7 together (via the `0x00000000` and `0x000000e0`/`0x60` writes), so
this would need isolated single-bit testing to pin down, which was not
done here given the device needed a physical power cycle to recover.

### Pulled the VTX's own `bb_match` — confirms GPIO39 was the right pin all along

Loop-mounted the already-pulled `walksnail-handoff/scratch/userapp0_padded.img`
(read-only: `udisksctl loop-setup -r -f ...` then `udisksctl mount -b
/dev/loopN`, per §2) and pulled `usr/bin/bb_match` straight from the VTX's
own filesystem.

**`cmp -l` against the goggles' copy (`work/fs/userapp/usr/bin/bb_match`):
only 20 bytes differ, at a fixed offset near the start of the file.**
`readelf -n` on both confirms exactly what that is: the `.note.gnu.build-id`
note (20 bytes, `NT_GNU_BUILD_ID`) — a different hash per build, but **not
a code difference**. Every other byte, including the entire GPIO-handling
logic, the `/sys/class/gpio/gpio...` string table, and the `echo '0'/'1' >
.../gpio128,137/value` LED strings, is byte-for-byte identical. **This
disproves the standing hypothesis that the VTX ships a different build of
`bb_match` with a different GPIO literal for its button.** It's the exact
same binary. GPIO39 was the right pin number after all.

Also checked `shell/run.sh` on the VTX's own image: `bb_match -t 0 &` is
started unconditionally, no profile/board-type gate around it (ruling out
"the button-poll task doesn't even run on this VTX's app profile" as an
explanation too).

**So why didn't it trigger?** Found a more specific, mechanistic answer
while checking this: `run.sh` also starts a **separate `fpv_sky_led`**
process (distinct from `fpv_sky_service`), and its own GPIO strings
confirm it drives the status LED via **GPIO128 and GPIO137** — bank 4
(`0x40480000`), nowhere near the bank 1 (`0x40420000`) register we wrote
to. That rules out "we directly hit the same register bits the LED driver
uses" as the mechanism for the stuck LED.

A better-fitting explanation: the AR9201 DTS marks **port A of each GPIO
bank as an interrupt controller/source** (`interrupt-controller;
interrupts = <0x00 0x64 0x04>` on bank 1's `gpio-controller@0`, i.e.
exactly the port containing GPIO39). Writing `SWPORTA_DDR`/`SWPORTA_DR`
directly via `/dev/mem`, bypassing the kernel's own IRQ-aware gpiolib
accessors entirely, can spuriously assert or confuse that bank's
interrupt line — a plausible, unglamorous explanation for a hang with no
clean crash signature (heartbeat running, then dead; LED frozen wherever
it happened to be at the moment of the hang, not specifically "forced
green" by our write). This would also explain why `bb_match_upgrade_key_task`
never saw a clean threshold trigger: if its own polling thread or the
whole system became IRQ-starved partway through the sequence, the 8-second
counting logic may simply never have run to completion, independent of
whether GPIO39 itself was the right pin (which it was).

**Net effect: the pin number is confirmed correct; the write mechanism
itself (direct register poke, bypassing the IRQ-aware driver path) is the
more likely reason this didn't work, not a wrong GPIO.** Further attempts
on this specific port should expect the same interrupt-interaction risk
regardless of which bit is targeted.

### Confirmed: only port A of each GPIO bank is interrupt-capable; GPIO137 is a safe, already-understood target

Checked the DTS systematically for all 5 GPIO banks
(`0x40400000`/`0x40420000`/`0x40440000`/`0x40460000`/`0x40480000`): in every
one, `interrupt-controller;` appears only on `gpio-controller@0` (port A,
bits 0-7 of the bank). Ports B/C/D (`gpio-controller@1/2/3`) never have it.
GPIO39 (bank 1, port A) is therefore inherently interrupt-capable, consistent
with the hang above.

`fpv_sky_led` drives the status LED via **two** different GPIOs that turn out
to sit on different kinds of port: GPIO128 (bank 4, port A, bit 0 —
interrupt-capable, same risk class as GPIO39) and **GPIO137** (bank 4, port B,
bit 1 — confirmed non-interrupt). Register addresses for GPIO137, standard
DW APB GPIO layout on bank 4's base `0x40480000`: `SWPORTB_DDR = 0x40480010`,
`SWPORTB_DR = 0x4048000c`, `EXT_PORTB = 0x40480054`.

GPIO137 is therefore the best candidate for any future raw `/dev/mem` GPIO
write test: already fully understood (it's the LED's own pin, so the stock
firmware already toggles it constantly with no ill effect), confirmed off the
interrupt-capable port, and gives an immediate, observable, low-risk result
(LED blink) to validate the write primitive without the hang risk hit above.
Not yet live-tested.

## UART debug pads: a real console, separate from the MSP UART

The VTX has a second, physically separate UART exposed on debug pads (found by
inspection, not MSP-related): `ttyS0`, wired to both **U-Boot** and the
**Linux login prompt** (`art_sirius login:`). This is unrelated to
`fpv_sky_service`'s MSP traffic on `ttyS1` — the two sections (§3) analyzing
`mspFcProcessReply`/the WRITE_STRING overflow are a dead end for *this* access
path, not because they were wrong, but because they're simply a different
UART than the one that matters for console access.

The VTX's own USB-C port is physically broken (unrelated to anything done in
this project — a pre-existing hardware fault), so these pads, soldered to a
USB-TTL adapter, are the primary working access path now. Confirmed live over
this console:

- U-Boot boots normally, `Hit Enter key to stop autoboot` works, drops to a
  working `=>` shell. Any non-blank command immediately triggers
  `### Please input uboot password: ###`; `welcome2anddy` (the goggles'
  password) is rejected. Full mechanism, live-verified reproduction under
  QEMU, and cracking status: `analysis/uboot-password.md`.
- Linux boots to `art_sirius login:` (standard getty), gated by the same
  unknown root password hash (`$1$ShTcuFXK$...`) being cracked in the
  background (see "Password cracking" above).

## Clean-system/upgrade mode needs a USB flash drive in host mode — dead end on this unit

A real "clean system" boot was captured (triggered by the physical GPIO39
button hold, not a raw register write — confirming the button path itself
works correctly, independent of the `/dev/mem` write risk discussed above).
It printed `STARTUP clean system COMPLETE` then looped
`not find upgrade file N` / `upgrade ...` ten times before giving up
(`upgrade finished, ret = -2`).

The actual work in that path is `/tmp/ar_fpv_upgrade -r 1 -v $BOARD_VER &`
(invoked from `/etc/init.d/start_clean_system.sh`, itself called from
`shell/run.sh` when `/local/sirius-clean-system-flag` exists or 8 arguments
are passed). `ar_fpv_upgrade`'s strings confirm what it's actually doing:
`opendir`/`readdir` over **`/media/*`**, looking for a filename with the
`Avatar_Sky_` prefix (`"find target file!path=/media/%s/%s"`,
`"not find upgrade file %d"`). That's a path for an **externally-mounted USB
mass-storage device plugged into the VTX acting as USB host** — not the
VTX's own storage chip, which is exposed the other way around (VTX as a USB
*device*/gadget to whatever it's plugged into).

Since the VTX's own USB-C port is physically broken, it cannot act as USB
host at all, regardless of pin/firmware details. **The prepared
SD/storage-chip password-reset injection
(`Avatar_Sky_39.44.19.;cd ..;...;sh x;.img`, §2) cannot work on this specific
unit** — it was never going to be found by this scan, broken port or not,
because the storage chip was never the right place for it; a true external
USB drive would be, but the port to plug one into no longer works. This isn't
a protocol/software problem to fix — it's a hardware dead end for this VTX.
No alternative SD slot exists on this board (USB is the only storage
interface besides the soldered eMMC).
