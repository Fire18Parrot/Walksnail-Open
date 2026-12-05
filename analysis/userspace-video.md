# V1 userspace video / display / UI pipeline

Source: static analysis of `work/fs/userapp` (39.44.18). No live-device
enumeration. The V1 OTA has no kernel/initramfs, so the V1 `rcS` argument order
is unconfirmed; statements that depend on it are marked.

## Confirmed startup order

From `work/fs/userapp/shell/run.sh`:

1. `DBUS_SESSION_BUS_ADDRESS=unix:path=/tmp/dbus-artosyn`; `rndis+hid_arto`
   gadget is configured.
2. `fpv_type` determines board; configuration is merged.
3. `uiapp` is mounted at `/gui`; Qt and `GlassesUI.zip` are unpacked to `/tmp`.
4. `boot_assist /dev/$2 --size0 0x8000000 ... &` starts the A7 RTOS (not a video
   application; see `analysis/baseband-rtos.md`).
5. After `/dev/ar_lancher` appears: `fpv_ldy --type grd --fpv_type $BOARD_VER &`.
6. Debug/HID services start; after `/dev/ar_overlay` appears:
   `ar_framebuffer.ko width=1920 height=1080 format=0`.
7. `fpv_beep_service &`, `fpv_grd_service $BOARD_VER &`, `bb_match -t 1 &`,
   `/local/shell/gui_run.sh $BOARD_VER $HW_VER &`, `screen_test.sh`.
8. `gui_run.sh` waits for `/dev/fb0` then runs
   `/tmp/GlassesUI -qws -nomouse -t $BOARD_VER -v $HW_VER` with
   `QT_QPA_PLATFORM=linuxfb:fb=/dev/fb0:...:size=1920x1080`.

The `run.sh` lines that call `/local/plugins/pluginctl boot` are the Walksnail-Open
addition, not stock startup. `run.sh` itself does not start `dbus-daemon`; the
clean-system `start_fb.sh` does.

## Pipeline elements and topology

`fpv_ldy` names these elements: `pipeline`, `bb_ap`, `misdata_maker`,
`hevc_parser`, `hevc_decoder`, `display_sink`, `tee_filter`, `avc_encoder`,
`icc_proxy_rpc_sink`, `icc_proxy_rpc_src`, `avc_parser`, `avc_decoder`.

High-confidence inference for the ground/live path (exact pad links not dumped):

```text
A7 baseband -> bb_ap / misdata_maker -> HEVC parser -> HEVC decoder
            -> display_sink -> AR display/overlay hardware
```

`tee_filter` / AVC / ICC elements support recording, playback or buffer export.
Source-side elements (`cam_src`, `hevc_encoder`, `bb_dev`, `enc_lowdelay_src`)
belong to the air/camera side.

The Qt UI is a separate plane: `ar_framebuffer.ko` opens `/dev/ar_overlay`, makes
a Linux framebuffer supporting only `ARGB8888`/`RGB888`/`RGB565`/`RGB1555`, and
`GlassesUI` draws through Qt `linuxfb` on `/dev/fb0`. Writing only to `/dev/fb0`
covers the UI plane, not the low-delay video plane.

`fpv_grd_service` imports `ar_multimedia_core_device_open`,
`ar_element_factory_get_obj_by_name` and `fbg_*`; it contains `display_sink-0`,
`fpv_sink_fb_init` and `fpv_fb_display_thread`, and appears to draw periodic
telemetry/OSD. It shares `libfpv_ui.so` with `GlassesUI`.

## Confirmed device nodes and names

| Node / name | Evidence |
|---|---|
| `/dev/ar_lancher` | launcher readiness; `libar_lancher.so` |
| `/dev/ar_overlay` | required before `ar_framebuffer.ko` |
| `/dev/fb0` | Qt UI / `fbg_fbdevSetup`; 1920x1080 |
| `/dev/bb_ap-0` | ground sink/baseband AP element device |
| `/dev/bb_dev-0` | source/baseband device |
| `/dev/baseband` | `fpv_ldy`, `fpv_grd_service`, `bb_match`, `GlassesUI` |
| `display_sink-0` | literal in `fpv_grd_service` |
| `pipeline-0`, `pipeline-2` | literals in `fpv_ldy` |
| `/dev/icc_proxy_rpc_sink-0` | ICC/buffer path in `fpv_ldy` |
| `/dev/icc_proxy_rpc_src-0` | ICC/buffer path in `GlassesUI` |
| `/dev/multimedia_core` | `libmedia_base.so` |
| `/dev/cam_server` | `libmultimedia.so` camera API |
| `/dev/remote_dvp_video_in` | DVP input API |
| `/dev/user_compositor-0` | `libmedia_base.so` compositor |
| `/dev/remote_audio_codec` | audio |
| `/dev/ar_display` | `GlassesUI` display/panel control |

No `/dev/isp*` node was found; ISP integration appears as `cam_src`,
`/dev/cam_server`, `vif_isp_mod`, and `VIF2ISP_TRANSFER_DIRECT`/`_DDR`. The main
pipeline does not use `/dev/videoN`; only `libcam_tuning_server.so` references
`/dev/video%d`.

## Formats

Confirmed element names include HEVC/H.265 encode/parse/decode and AVC/H.264
branches. Large FFmpeg codec lists inside `fpv_ldy`/`GlassesUI` do not prove
those codecs are used live. Display metadata includes `display_out_width`,
`display_out_height`, `display_fix_fps/den`, `display_interlace_mode`,
`enc_output_fps_num/den`; invalid output is forced to 1920x1080. `libavp_buffer.so`
exposes `ar_video_stream_get_format` and raw/encoded interfaces;
`libmedia_base.so` has `VideoBitstreamBuffer`, `VideoYUVDataBuffer`,
`VideoYUVDateFormat` (layouts/enums unknown).

## DBus control surface

Socket `/tmp/dbus-artosyn`.

**`fpv_ldy`:** service `com.artosyn.lowdelay`, path `/com/artosyn/lowdelay`,
interface `com.artosyn.lowdelay.interface`. Methods `GetStatus`, `SetLogState`,
`StartStream`, `StopStream`; signals include `PipelineStateChanged`,
`VideoInputState`, `NetworkStatus`, `ErrInfo`. DBus is control/status, not the
video transport.

The generated client (`liblowdelay_client.so`) fixes the exact lowercase method
names and signatures: `get_status()`, `start_stream()`, `stop_stream()`,
`set_log_state(u)`. See `analysis/plugin-video-api.md` for the callable surface.

**`bb_match`:** interface `com.artosyn.lowdelay.if`, method/signal
`PipelineStatus` plus BB lock/network/match-status/MAC-ID/out-of-range and
print controls and start/stop/LED signals. Exact service name/path not fully
established.

**Libraries (not confirmed `DT_NEEDED` of the stock V1 live path):**
`libpipeline_ctl.so` uses `com.media.pipeline.ctl.%s`, path
`/com/media/pipeline/ctl`, interface `com.media.pipeline.ctl.interface`, methods
`ar_pipeline_get`/`ar_pipeline_set`; `libdbus_manager.so` has `pcam`/`mcam`/
`vwave` mappings. Do not assume these are active.

## Key symbols

| File | Symbol | VA | Size |
|---|---|---:|---:|
| `usr/bin/fpv_ldy` | `main` | `0x51830` | 1318 |
| | `ar_lowdelay_driver_init` | `0x558b0` | 836 |
| | `ar_lowdelay_gdbus_create` | `0x56100` | 128 |
| | `ar_lowdelay_sink_init` | `0x5788c` | 2696 |
| | `ar_lowdelay_src_init` | `0x5955c` | 2328 |
| | `fpv_video_gnd_init` | `0x603f0` | 244 |
| `usr/bin/fpv_grd_service` | `fpv_sink_fb_init` | `0x12870` | 152 |
| | `fpv_fb_display_thread` | `0x13e08` | 2814 |
| | `main` | `0x15080` | 492 |
| `usr/lib/libmultimedia.so` | `ar_multimedia_core_device_open` | `0x6728` | 132 |
| | `ar_element_factory_make_many` | `0x6920` | 500 |
| | `ar_pipeline_add_many` | `0x6d34` | 280 |
| | `ar_video_codec_open` | `0x9f88` | 112 |
| `usr/lib/libavp_buffer.so` | `ar_video_stream_get_format` | `0x28ec` | 264 |
| | `icc_proxy_rpc_push_buffer` | `0x4c80` | 320 |
| `usr/lib/libar_lancher.so` | `ar_lancher_open` | `0x96c` | 104 |
| `usr/lib/libfpv_ui.so` | `fpv_get_periodic_info` | `0x750` | 164 |

## UVC

V1 normal boot requests only `rndis+hid_arto`; no V1 `uvc_service` or active UVC
configuration was found. The Sky initramfs
`etc/init.d/usb_gadget_configfs.sh` documents configfs UVC/HID/H.265 layouts
(`uvc.usb0` control/streaming MJPEG/NV12/YUY2/H.264/H.265) and UDC names
`60500000.dwc3`/`60300000.cadence_usb`, but that is SDK reference, not proof of
V1 runtime UVC. The gadget video node number is undetermined.

## Instrumentation / replacement points

1. `LD_PRELOAD` over `libmultimedia.so`: log `ar_element_factory_make_many`,
   `ar_pipeline_add_many`, `ar_pad_link_by_element`, `ar_pipeline_ctrl_open`,
   `ar_video_codec_open` to dump element names, pads, properties, formats.
2. Encoded new source: intercept `bb_ap`/`misdata_maker`, keep HEVC
   parser/decoder/display. Narrowest live-video injection point.
3. Raw/YUV new source: `ar_video_stream_*` + `MediaBufferSink::GetBuffer(
   VideoYUVDataBuffer&)` into `display_sink`, bypassing decoder. Buffer ABI and
   zero-copy ownership are blockers.
4. Full userspace replacement of `fpv_ldy`, preserving launcher registration,
   pipeline state, DBus and local control protocols, and recording messages.
   Keep `boot_assist`/RTOS initially.
5. UI-only replacement of `/tmp/GlassesUI` or direct `/dev/fb0` drawing; account
   for `fpv_grd_service` drawing independently.

Blockers: no live enumeration, missing V1 initramfs, undocumented multimedia/ICC
ioctls and buffer layouts, no confirmed pad-link dump, no proven V1 UVC service.
