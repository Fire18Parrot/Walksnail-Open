# Key input and the mod-menu trigger

Scope: how the goggles read the glass keys, how BACK was identified, and how
`keymon`/`modmenu` use the same hardware.

## Key path in `fpv_grd_service` (39.44.18)

| Symbol | Address | Role |
|---|---:|---|
| `fpv_key_thread` | `0x14c41` | polls ADC channel 6, debounces, logs `pressed_time`, calls the handler |
| `read_adc_raw_data` | `0x15b21` | wrapper: channel 6 -> `0x159c8` |
| `0x159c8` | `0x159c8` | ADC read sequence (below) |
| `get_glass_key_type` | `0x13019` | scales the raw value and matches the key table |
| `fpv_glass_handle_key_event` | `0x131a5` | sends the key packet to the UI / runs the record action |

### ADC registers

From the disassembly of `0x159c8`:

| Address | Use |
|---|---|
| `0x60632018` | control/status; if non-zero, written back and mirrored to `0x60632800` |
| `0x60632038` | channel select (low byte; channel 6 for keys) |
| `0x60632040` | config, written `0x8c` before a conversion |
| `0x60632810` | result; polled until `>= 0x73`, with a 9 ms retry delay |

`fpv_key_thread` calls `read_adc_raw_data(6, 0)`; the same channel is used for
all glass keys.

### Scaling and key table

`get_glass_key_type` computes:

```
scaled = ((raw * 0x708) * 0x401005 >> 32) adjusted and >> 9
```

which is effectively `raw * 1.759` (see `keymon --map`). It then reads the
table at virtual address `0x28318` (file offset `0x8318`), eight entries of
`{u32 key_type; u32 threshold;}`, and accepts a key when
`threshold - 100 <= scaled < threshold + 100`:

| Key type | Threshold | Raw (approx) | Name |
|---:|---:|---:|---|
| 6 | 400 | 227 | record |
| **7** | **600** | **341** | **back** |
| 0 | 800 | 455 | up |
| 2 | 1000 | 568 | left |
| 3 | 1200 | 682 | right |
| 4 | 1400 | 795 | middle |
| 1 | 1600 | 909 | down |
| 5 | 1800 | 1023 | match |

No match returns key type 8 (none). The enum order is **[I]** from the handler's
jump table and the string order (`up, down, left, right, middle, match, record,
back`); the ADC values and table are **[C]** from the binary.

## `keymon`

- Maps `0x60632000` via `/dev/mem`, issues the same channel/config writes, and
  polls `0x60632810` every 50 ms.
- Requires three stable polls before accepting a key, then tracks how long BACK
  (type 7) is held.
- After 10 s it runs `/local/plugins/modmenu/on-hold.sh` in a detached shell.
- Logs key transitions to the plugin log.
- Watchdog: if `modmenu` dies without restoring the UI, `keymon` sends
  `SIGCONT` to the PID in `/tmp/modmenu.ui_pid`.

Self-test: `keymon --map 341` prints `raw=341 scaled=600 key=7`.

## `modmenu`

- `SIGSTOP`s `GlassesUI` (found with `pidof`), waits 150 ms, then draws on
  `/dev/fb0` with an 8x12 bitmap font.
- Uses the same ADC map for navigation: up/down/middle/back.
- On exit (BACK, Exit, idle 120 s, signal, or atexit) it `SIGCONT`s the UI.
- Takes an `flock` on `/tmp/modmenu.lock` so a double trigger cannot run two
  menus.
- Plugin actions call `pluginctl start|stop|restart <id>`; scripts run with
  `sh <file>` in the background and log to `/record/modmenu-<name>.log`.

## Open items

- The enum mapping (back = 7) is inferred from the handler table; a hardware
  key test should confirm it.
- The ADC writes are concurrent with `fpv_grd_service`; the stock service and
  `keymon` write the same values, but this was not exercised on hardware yet.
- The framebuffer may be double-buffered; `modmenu` draws both buffers. The
  visible result and the UI repaint after `SIGCONT` need a device test.

## Key transport discovery (corrected)

The Qt UI and `tty0` hooks were a dead end: `GlassesUI` does **not** receive
keyboard events through `QKeyEvent` or `/dev/tty0` on this firmware.

Keys travel as **UDP on loopback**:

```
fpv_grd_service  ->  127.0.0.1:6222
payload: 40 <key> <flag>     (3 bytes)

key:  0=UP 1=DOWN 4=MIDDLE 6=RECORD 7=BACK
flag: 0=normal  1=long-press
```

`GlassesUI` binds `127.0.0.1:6222` and is the stock consumer; a MIDDLE press
opens the stock menu. `modmenu` must therefore **sniff** these packets
(AF_PACKET on `lo` + BPF), not bind the port.

### Do not restart GlassesUI manually

`GlassesUI` threads can get stuck in `D` state inside `icc_receive` (display
RPC). They keep `127.0.0.1:6222` bound even after the process is killed, so a
freshly started UI cannot bind it and **all stock keys stop working**. SIGKILL
cannot clear `D`-state threads; only a full power cycle does.

Consequence: never kill/restart `GlassesUI` for development. Install UI-side
changes into `gui_run.sh` and power-cycle instead.

### Open/close handling

A BACK long-press (`7/1`) opens the menu. The service also emits trailing
`7/0` packets around the same gesture, so `modmenu` ignores BACK for 2 s after
opening, and for 1.5 s after closing. Slow work (16 MB snapshot/draw) must stay
out of the key-drain loop or loopback duplicates slip past the dedupe window
and close the menu immediately.


## Swallowing keys: keyshim (added)

Passive sniffing leaves the stock UI reacting to every press. Options checked:

| Option | Verdict |
|---|---|
| netfilter / tc drop on `lo` | no netfilter or tc modules in the 4.9 goggles tree (`work/fs/userapp/mod`, `shell`); not available **[C]** for shipped modules, kernel config not verified |
| take over UDP 6222 | `GlassesUI` owns it, and a killed UI leaves it bound in D-state |
| fd injection into `GlassesUI` | `pidfd_getfd` needs kernel 5.6; 4.9.38 here **[C]** |
| restart `fpv_grd_service` live | unsafe, UI/RPC coupling |
| `LD_PRELOAD` on the sender | works: `fpv_grd_service` is dynamic glibc armhf and imports `sendto`, `send`, `connect` **[C]** |

`plugins/keyshim` wraps `sendto()`/`send()` in `fpv_grd_service`, mirrors key
datagrams to `127.0.0.1:6223` (`40 key flag grabbed`) and swallows them while
`/tmp/keygrab` names a live PID. It is activated by a one-line `run.sh` change
(`LD_PRELOAD=` on the `fpv_grd_service` start line) and applies from the next
boot. **[I]** that key delivery goes only through those two calls: the import
table says so, but it is not verified on hardware. **[I]** `fpv_glass_handle_key_event`
may also act on RECORD inside the service regardless of the UDP packet, so the
shim cannot suppress that action.
