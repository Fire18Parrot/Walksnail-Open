# Alpha (20.22.4) UART boot log — annotated

Source: serial capture from the V1 goggles after downgrading 39.44.15/18 -> alpha
via an SD OTA. Quoted fragments are verbatim from the log; commentary is ours.

## Headline

- **Root shell obtained on the serial console**: `art_sirius login: root` /
  `login[254]: root login on 'ttyS0'` / `~ #`. The alpha root password is
  `artosyn` (matches the md5crypt hash in `old-firmware-root.md`). No exploit
  needed — this is a first-class test bench.
- The downgrade was done by an SD OTA whose image reports version **99.22.4**
  while actually installing 20.22.4 — a **version-spoofed (anti-downgrade
  bypass) OTA**; the file on the card was `/media/mmcblk0p1/Avatar_Gnd_99.22.4.img`.

## Boot chain (confirmed on hardware)

```
Artosyn ROM code V1.01-Oct 24 2017-10:54:53
  -> SPL 2017.07Arto         (Mar 03 2026 for 39.x;  Jun 25 2022 after alpha)
  -> U-Boot 2017.07Arto      (same dates)
  -> "bootm 0x83000000 - 0x83800000"  kernel @0x83000000, dtb @0x83800000
  -> Linux initramfs "/etc/init.d/rcS" -> STARTUP -> getty + run.sh -> services
```

- Flash: `w25q512jveiq`, 64 MiB, quad, 4-byte addressing.
- Kernel uImage: **"uncompressed"**, alpha Data Size `8075544`, Load/Entry
  `0x83000000`. (39.x kernel Data Size `7301824`.)
- Boot console: `console=ttyS0,115200,earlyprintk loglevel=1,quiet`.

## Partition layouts (from `mtdparts` in bootargs)

**39.x (before downgrade)** — dual A/B, separate ui:

```
64k@0(romcode),512k(spl0),512k(spl1),64k(gpt),2M(factory),3584K(logo),
64K(env0),64K(env1),256K(optee0),256K(optee1),512K(uboot0),512K(uboot1),
8M(kernel),64K(dtb0),64K(dtb1),13M(userapp0),13M(userapp1),15M(uiapp),6M(a7_rtos)
```

**alpha 20.22.4 (after downgrade)** — single dtb, single big userapp, no uiapp:

```
64k@0(romcode),512k(spl0),512k(spl1),64k(gpt),2M(factory),3584K(logo),
64K(env0),64K(env1),256K(optee0),256K(optee1),512K(uboot0),512K(uboot1),
8M(kernel),64K(dtb),29824K(userapp),6M(a7_rtos)
```

Consequences: on alpha `/local` mounts `mtdblock15` (39.x: `mtdblock16`, with
`uiapp` at 16), and the Qt UI ships as `/gui/GlassesUI.zip` extracted at boot
(`Archive: /gui/GlassesUI.zip / inflating: GlassesUI`) rather than a separate
`uiapp` partition.

## OTA upgrade (SD, on-device)

`fpv_key_upgrade` triggers, `/tmp/start_fb.sh` runs `/tmp/ar_fpv_upgrade`, which
printed (verbatim, abridged):

```
Artosyn Upgrade, Version: Mar  3 2026 14:24:02 len:34603877
Verify upgrade image success
magic: 0x4152544f  hash size: 0x20  sig size: 0x100 ... rom_size: 0x10000  loader_size: 0x80000
RSA Signature: 16 75 8b dd ...
Upgrade image version: sirius-0.0.0.1
```

- Confirms `ota-signature.md`: OTRA magic `0x4152544f`, 32-byte hash, 256-byte
  RSA signature, `rom_size 0x10000`, `loader_size 0x80000`.
- The upgrade **verifies the signature** even on the "force upgrade" path, so an
  unsigned custom OTA will not pass here.
- Segment payloads carry their own magics: `4f 54 52 41` ("OTRA") for
  optee/uboot/a7_rtos; `27 05 19 56` (uImage) for kernel. `env0` is plain text
  (`ba 04 45 03 62 61 75 64 72 61 74 65 ...` = `baudrate=115200\0board=artosy…`).
- GPT is rewritten (`gpt_fill_pte_upgrade`) to the *new* layout — hence the
  partition-table change above.

## Services / run flow (alpha)

- `run.sh` -> `run fpv` -> `run arcast-p3` (39.x used a different chain).
- `mergeUserConfig2sdk` runs (see `exploit-surface.md`); log shows the freq
  tables and `Not found std_cracked_file/pwr_cracked_file/pwr_calibration_file`
  (no unlock files on the card at that moment).
- a7_rtos bring-up via CEVA/freeRtos file-op tasks (cores 0..4), then
  `rpc_register_dev_handle` for `rpc_dma_mem, remote_cmd, axi_dma, remote_spi,
  remote_audio_codec, sys_info, remote_i2c, multimedia_core, ar_lancher,
  ar_display, ar_overlay, pipeline-*, /dev/baseband, bb_ap-0, hevc_parser-0,
  hevc_decoder-0, avc_encoder-0, avc_decoder-0, icc_proxy_rpc_sink/src-*`.
- `ar_bb_open open failed, fd -1.` repeated: userspace races the baseband device
  coming up; resolves once `/dev/baseband` registers (idx 12).
- Network: `ar_dbg_service with RNDIS`, TCP servers on 9960/9963.
- WLAN chip id `19:00:7b:c0`; `rx-chipid=19007bc0 hw=12`.

## The MP4 / DVR surface is real and populated

After the SD mounts at `/media/mmcblk0p1` (= `/record`), the UI enumerated real
recordings on the card:

```
fileidx=52, name=/record/AvatarG0052.mp4
fileidx=3,  name=/record/AvatarG0003.mp4
...
```

and the user entered `enterPlayback`. That is exactly the root-owned FFmpeg 4.4
MOV parser path (`exploit-surface.md` §5) — now confirmed reachable with real
files on the card.

## `mergeUserConfig2sdk` output cross-check (alpha)

```
Not found std_cracked_file !!!
bb_stb: 2, video_br: 1, brightness: 9
band_width: 0, slot_5_8_g_freq_num: 4 5735000 5770000 5805000 5839000
band_width: 1, slot_5_8_g_freq_num: 4 5695000 5770000 5878000 5839000
fpv_set_freq_table, num is: 4
Not found pwr_cracked_file !!!
```

Same tool/keys as the V1 39.x analysis; `freq_num` matches the array lengths in
`bb_factory_cfg.json` (`slot_5_8_g_20m_freq_table` etc.).
