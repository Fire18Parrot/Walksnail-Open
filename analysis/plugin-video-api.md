# Plugin-facing video pipeline API (V1, 39.44.18)

Scope: what a sideloaded plugin can observe or control in the live video path,
and the evidence for each statement. This complements `analysis/userspace-video.md`
(topology) with the *callable* surface: D-Bus methods, device nodes, libraries
and the undocumented local command server.

Tags: **[C]** confirmed from extracted binaries/scripts, **[I]** strong
inference from symbols/strings, **[S]** speculation or unresolved.

---

## 1. Method

Everything below comes from the extracted 39.44.18 `userapp` tree:

- `shell/run.sh`, `shell/start_fb.sh`, `shell/gui_run.sh`
- `usr/bin/fpv_ldy` (4.0 MB, links `liblowdelay_client.so`, `libmultimedia.so`)
- `usr/bin/fpv_grd_service` (key/OSD/record command service)
- `usr/bin/lowdelay`, `usr/bin/lowdelay_net`
- `usr/lib/liblowdelay_client.so`, `libmultimedia.so`, `libar_fpv_mp4.so`,
  `libarcast_client.so`, `libdbus_manager.so`, `libartosyn.so`
- `mod/` and `shell/ar_framebuffer.ko`
- `factory/codec_cfg/live555_xvr.config`

No live-device tracing was performed for this document; runtime items that need
confirmation are listed in §9.

---

## 2. Topology (sink / goggles)

```text
AR8003 RF -> baseband 0x6068 (OFDM demod, LDPC/HARQ)
          -> A7 RTOS -> /dev/ar_lancher
          -> fpv_ldy
               pipeline: bb_ap -> hevc_parser -> hevc_decoder
                         -> display_sink -> /dev/ar_display
               control:  com.artosyn.lowdelay on the session bus
          -> fpv_grd_service (keys, OSD, record commands)
          -> GlassesUI (Qt on /dev/fb0 via linuxfb)
          -> ar_framebuffer.ko (1920x1080, /dev/ar_overlay)
```

**[C]** startup order from `run.sh`: `boot_assist` → wait `/dev/ar_lancher` →
`fpv_ldy --type grd` → wait `/dev/ar_overlay` → `ar_framebuffer.ko width=1920
height=1080 format=0` → `fpv_grd_service`, `bb_match`, `gui_run.sh`.

**[C]** `fpv_ldy` links `liblowdelay_client.so` and `libmultimedia.so`; the
lowdelay service is therefore owned by `fpv_ldy`, not by the separate
`lowdelay` binary (which is the air/USB-side application started by
`start_arcastpro_ld.sh`).

**[I]** `display_sink-0` and `pipeline-0`/`pipeline-2` are the element names
used by `fpv_grd_service`/`fpv_ldy`; exact pad links are not dumped.

---

## 3. Control surface: `com.artosyn.lowdelay`

Recovered from `liblowdelay_client.so` (`ar_lowdelay_dbus_generated.c` strings
and the generated `interface_info`):

| Item | Value |
|---|---|
| Bus | session (`DBUS_SESSION_BUS_ADDRESS=unix:path=/tmp/dbus-artosyn`) |
| Name | `com.artosyn.lowdelay` |
| Object | `/com/artosyn/lowdelay` |
| Interface | `com.artosyn.lowdelay.interface` |
| Methods | `get_status` `()` → `v` (variant holding `ai`); `start_stream` `()` → `()`; `stop_stream` `()` → `()`; `set_log_state` `(u)` → `()` |
| Signals | `pipeline_state_changed`, `video_input_state`, `network_status`, `err_info` |

**[C]** for names, object path and method names (literal strings in the
generated client). **[I]** for the exact signature mapping: the strings
`()`, `(@a(i))`, `(u)`, `(uu)`, `(u@a(i))` are the `g_variant_new`/`g_variant_get`
format strings emitted by the generated code. In D-Bus terms the reply of
`get_status` is a single variant (`v`) containing an `ai`, and the state
signals are `uu` / `uv` respectively; the mapping of each signal to its
signature is inferred from declaration order, not from XML (the XML is compiled
into static arrays).

`get_status` returns `@a(i)` — a variant containing an array of `int32`. The
field semantics are not decoded; treat it as opaque and log changes. The client
wrappers are `ar_lowdelay_service_get_status`, `ar_lowdelay_start_stream`,
`ar_lowdelay_stop_stream`.

Shell access works because the image ships `gdbus`, `dbus-send`,
`dbus-monitor` and `dbus-daemon`:

```sh
gdbus call --session --dest com.artosyn.lowdelay \
  --object-path /com/artosyn/lowdelay \
  --method com.artosyn.lowdelay.interface.get_status
```

**[C]** `bb_match` also contains `com.artosyn.lowdelay`; `userspace-video.md`
records a second `com.artosyn.lowdelay.if` interface there. Do not assume both
are always exported.

---

## 4. Camera / media control surface (`mcam`)

`libarcast_client.so` is a generated GDBus client for the media-camera service.
It is present in the goggles image even though the camera side is normally the
air unit.

| Item | Value |
|---|---|
| Name | `com.artosyn.mcam` |
| Object | `/com/artosyn/mcam` |
| Interface | `com.artosyn.mcam.interface` |
| Sibling names | `com.artosyn.pcam`, `com.artosyn.vwave` (`libdbus_manager.so`) |

Method families found as generated handler strings **[C]**:

```
start_stream  stop_stream  pause_stream  resume_stream
get_state  is_running  set_output_type  get_output_type
start_recorder  stop_recorder  set_recorder_duration  get_recorder_duration
do_capture
set_video_res  set_video_framerate  set_video_bitrate_mode
set_zoom_rate  set_manual_wb  get_manual_wb  get_video_info
set_camera_tunning  get_camera_tunning
set_audio_channel  get_audio_channel
update_time  get_time  set_bb_id  get_bb_id  start_bb  stop_bb  get_bb_status
```

The C wrappers are `ar_cast_start_stream`, `ar_cast_start_recorder`,
`ar_cast_do_capture`, `ar_cast_set_video_resolution`,
`ar_cast_set_video_frame_rate`, `ar_cast_set_video_bitrate_mode`,
`ar_cast_set_video_zoom_rate`, `ar_cast_set_audio_volume`, and so on.

**[I]** `mcam` is the air-unit/camera service; the goggles may only expose it
when acting as a source (or not at all). The client library and the hardcoded
`192.168.1.1`/`192.168.1.2` peer addresses in `lowdelay_net` show that the
same media stack is used over the wired/USB link. Confirm with
`dbus-send --session --print-reply --dest=org.freedesktop.DBus / org.freedesktop.DBus.ListNames`
on the device before relying on it.

---

## 5. Undocumented local command server (TCP 6222)

`fpv_grd_service` starts a TCP server in `fpv_grd_ui_socket_server_init`
(Thumb function at `0x12bd9` in the 39.44.18 binary):

```
movw r3, #0xbba0 ; movt r3, #0xd      ; 900000 (SO_RCVTIMEO, 0.9 s)
socket(AF_INET, SOCK_STREAM, 0)
setsockopt(...)
movw r0, #0x184e                       ; 6222
bl   htons
strh <port>,[sockaddr+2]
str  <INADDR_ANY>,[sockaddr+4]
bind(fd, ...); listen(fd, 5)
```

and the UI side, `fpv_client_ui_socket_trans` (`0x12f2c`), connects to
`127.0.0.1:6222` (`movw r3, #0x6ac4` = `"127.0.0.1"`, then the same `0x184e`
port constant). The service logs `get cmd from socket!!!!...`, and command
handlers include:

```
fpv_video_cmd_record_start / _stop / _trig
fpv_video_cmd_set_res / _set_ev / _set_awb / _set_scenes / _set_sat
fpv_video_cmd_set_rec_auto / _set_rec_dev / _set_rec_loop
fpv_video_cmd_set_angle / _set_ch0_focus / _set_ch1_preference
```

**[C]** for the port, bind/listen/connect constants, function names and command
handler names. **[I]** that the listener is reachable over the RNDIS interface
(`INADDR_ANY`); this has not been tested from the host.

**[S]/warning:** the wire format is a framed packet with header and payload
checksums (`Packet Format ERROR`, `head checksum error`, `payload checksum
error`, `fpv_send_protocol_packet`), and some accepted commands are literally
`devmem 0x60680278 32` / `devmem 0x60680234 32 0x%x`. This looks like an
unauthenticated root-level control channel if reachable. It is **not** a
supported plugin API. Do not send crafted packets; capture the UI's own traffic
first (§9).

---

## 6. Recording path

**[C]** `libar_fpv_mp4.so` exports:

```
fpv_record_cfg  fpv_record_init  fpv_record_start  fpv_record_stop
fpv_record_get_status  fpv_record_service
```

and contains `/dev/avc_encoder-0`, `/dev/icc_proxy_rpc_sink-0`,
`avformat_write_header`, `av_interleaved_write_frame`, `av_write_trailer`,
`h264_start_frame`, `isIdrFrame`. It muxes H.264 into MP4.

**[C]** `fpv_grd_service` handles the record key (`It is glass record key`,
`fpv_glass_handle_key_event: GLASS_KEY_REC`, `fpv_video_cmd_record_start/stop/
trig`) and forwards commands through the TCP server.

**[I]** The recorder is normally driven by `GlassesUI`/`fpv_grd_service`, not
by `fpv_ldy`; `fpv_ldy` does not link `libar_fpv_mp4.so`.

A plugin cannot start recording from shell alone: there is no documented
file/flag interface. Options are the C API (needs an ARM helper) or the
undocumented TCP command (needs protocol capture).

---

## 7. Display and overlay

| Node | Role | Evidence |
|---|---|---|
| `/dev/fb0` | Qt UI framebuffer, 1920x1080, ARGB8888/RGB888/RGB565/RGB1555 | `ar_framebuffer.ko`, `test_framebuffer`, `gui_run.sh` |
| `/dev/ar_overlay` | overlay device required by the framebuffer module | `run.sh` wait loop |
| `/dev/ar_display` | panel/display control | `ar_display_ctl` |
| `display_sink-0` | video sink element | `fpv_grd_service`, `fpv_ldy` |

**[C]** `test_framebuffer` shows the expected access pattern: `open("/dev/fb0")`,
`FBIOGET_FSCREENINFO`, `FBIOGET_VSCREENINFO`, `mmap`, then draw. `fbg_*` font
helpers are internal to that tool.

**[I]** Writing `/dev/fb0` while `GlassesUI` is running fights Qt's repaint;
the video plane is separate from the UI plane. A safe overlay needs the
compositor/canvas API (`ar_gui_*` in `libmultimedia.so`) or coordination with
the UI, not raw fb0 writes.

---

## 8. Capability matrix

| Capability | Shell plugin | C helper | Notes |
|---|---|---|---|
| Read stream state | Yes | Yes | `get_status` |
| Log state changes | Yes | Yes | poll (robust) or `dbus-monitor` |
| Start/stop stream | Yes | Yes | may disrupt live video |
| Toggle service logging | Yes | Yes | `set_log_state(u)` |
| Enumerate pipeline state | Partial | Yes | `ar_pipeline_ctrl_get_state` |
| Snapshot / photo | No | Yes | `ar_pipeline_ctrl_snapshot_picture`, `ar_cast_do_capture` |
| Start/stop DVR | No | Yes | `fpv_record_*`, `ar_cast_start_recorder` |
| Change resolution/FPS/bitrate | No | Yes | `ar_cast_set_video_*` |
| Draw OSD | Risky | Yes | fb0 vs `ar_gui_*` canvas |
| Read decoded frames | No | No public API | decoder is internal to `fpv_ldy` |
| Capture encoded stream | No | No public API | `tee_filter` exists; ABI undocumented |
| Network video (USB) | No | Partial | `lowdelay_net`, 192.168.1.1/2 |

"Shell plugin" means BusyBox ash with `gdbus`/`dbus-send`/`dbus-monitor` and
file access, no compiler on device.

---

## 9. Unknowns and the experiment that settles each

1. **Exact `get_status` layout.** Run the on-device `pipeline-info` plugin and
   compare the array across states (no signal, bound, recording, menu).
2. **Signal argument layout.** `gdbus monitor --session --dest com.artosyn.lowdelay`
   while exercising the UI; record `(u,u)` vs `(u,@a(i))` payloads.
3. **mcam ownership.** `dbus-send ... ListNames`; if absent, check whether it
   appears when the unit acts as a camera source.
4. **TCP 6222 framing.** `tcpdump -i lo -X port 6222` while pressing record;
   then decide whether a helper is worth writing. Treat as security-sensitive.
5. **Record path from a plugin.** Check whether `fpv_record_start` can be called
   concurrently with `fpv_grd_service` (exclusive `/dev/avc_encoder-0`?).
6. **Overlay cooperation.** Test `/dev/fb0` double-buffering and whether Qt
   restores its plane; otherwise use `ar_gui_*`.
7. **Frame access.** Look for a `tee_filter`/`libavp_buffer` consumer ABI before
   claiming a plugin can tap frames; none is exported today.

---

## 10. Confidence summary

| Claim | Tag |
|---|---|
| `fpv_ldy` owns `com.artosyn.lowdelay`; interface/path/methods as listed | C |
| Method signatures `()`, `(@a(i))`, `(u)` | I |
| Session bus socket `/tmp/dbus-artosyn`; `gdbus`/`dbus-send` present | C |
| `fpv_grd_service` TCP server on 6222, UI connects to 127.0.0.1:6222 | C |
| Command handlers include record start/stop/trigger | C |
| Wire format is framed/checksummed | C (strings) / I (layout) |
| `libar_fpv_mp4` records H.264 to MP4 via `/dev/avc_encoder-0` | C |
| `mcam` method list; service may be air-side | C list / I ownership |
| `/dev/fb0` is the UI plane, video plane separate | C/I |
| No public decoded-frame API | I (absence of exports) |
