# Linux <-> A7 RTOS baseband interface

Source: static analysis of `work/fs/userapp/usr/lib/libar_bb.so`,
`libartosyn.so`, `work/a7_rtos.bin`, `work/sky_extracted/vmlinux.bin` and
`work/gnd_extracted/dtb0.img`. The ioctl request codes below were independently
confirmed by QEMU syscall tracing (`analysis/qemu.md`), which saw
`0xc108410f`, `0xc1084106` and `0xc00c4110` issued against `/dev/baseband`.

## Topology

```text
Walksnail Linux apps
  -> libar_bb.so
  -> /dev/baseband
  -> Artosyn ICC kernel driver
  -> 64 KiB ICC shared memory at 0x83840000, SGI notifications CPU0 <-> CPU3
  -> A7 RTOS baseband command/RPC handlers
  -> RF8003/RF8003S and channel/PHY state machines
```

`/dev/baseband` string offsets: `libar_bb.so` `0x9e88`, `0xa060`;
`bb_cfg` `0x1cc4`; `bb_match` `0xc4f8`; `a7_rtos.bin` `0x410214`.

`ar_bb_open` (`libar_bb.so` VA `0x275c`) allocates a `0x6c`-byte handle, opens
the device with flags `0x00101002` (`O_RDWR|O_DSYNC|O_SYNC` — matches the QEMU
trace), and stores the fd at handle `+0x0c`. Other fields: command maximum
`+0x14`, message mask `+0x28`, mutex `+0x54`.

Related but distinct nodes: `/dev/icc`, `/dev/ion`, `/dev/mem`, and the
media-side `icc_proxy_rpc_*`. **Uncertainty:** the `/dev/baseband` string is
absent from the raw Sky kernel, so its misc-device producer is unidentified
(it may be created through the ICC infrastructure, or the V1 kernel differs).

## Baseband ioctl ABI (confirmed from user space)

| ioctl | Decoding | Use |
|---|---|---|
| `0xc108410f` | `_IOWR`, 264 B, type `'A'`, nr `0x0f` | fixed-size baseband command/reply |
| `0xc1084106` | `_IOWR`, 264 B, type `'A'`, nr `0x06` | acquire an incoming message |
| `0xc00c4110` | `_IOWR`, 12 B, type `'A'`, nr `0x10` | variable-length command/RPC envelope |

Call sites: `ar_bb_give_cmd_less` `0x2574` issues `0xc108410f` at `0x263e`; the
variable-length helper at `0x2684` issues `0xc00c4110` at `0x26c4`;
`ar_bb_recv_msg_acquire` `0x4ae8` issues `0xc1084106` at `0x4b70`.

### Fixed-size command envelope (264 bytes)

```c
struct bb_fixed_msg {   /* proved size 0x108 */
    uint32_t command;   /* +0x00 */
    uint32_t length;    /* +0x04: max(send_len, recv_len) */
    uint8_t  data[0x100]; /* +0x08 */
};
```

Send/receive lengths above `0xff` are rejected; outgoing data is copied to `+8`
and reply data copied back from `+8`. `ar_bb_recv_msg_acquire` allocates `0x108`
bytes, invokes nr `0x06`, and returns `allocation + 8`;
`ar_bb_recv_msg_release` (`0x4bc8`) frees `pointer - 8`. The two header words on
the receive path are not fully confirmed.

### Variable-length envelope (12 bytes)

```c
struct bb_ioctl_arg {   /* proved size 0x0c */
    uint32_t command;   /* +0x00 */
    uint32_t length;    /* +0x04: max(send_len, recv_len) */
    void    *user_buffer; /* +0x08 */
};
```

`ar_bb_send_command` (`0x2c1c`) uses this via handle `+0x0c`.

### Command words (inside the payload, not the ioctl)

| Command | API |
|---|---|
| `0x06010001` | `ar_bb_get_status` (`0x2954`); reply is `0x3c` bytes |
| `0x06010002` | `ar_bb_set_msg_mask` (`0x2b4c`) |
| `0x06010005` | `ar_bb_set_cmd_max_size` (`0x2a6c`) |
| `0x06010006` | `ar_bb_get_cmd_max_size` (`0x2adc`) |
| `0x06010011` | slot reconfiguration, `0x24`-byte struct |
| `0x06040000 \| msg_id` | RPC message path (`ar_bb_rpc_l2r_msg`) |

### RPC packet

`ar_bb_rpc_l2r_msg` (`0x75c4`), payloads up to `0x200` bytes:

```c
struct bb_rpc_packet {
    uint16_le total_length;  /* +0: payload length + 8 */
    uint8_t   reserved[2];   /* +2 */
    uint8_t   group;         /* +4: normally 1 */
    uint8_t   msg_id;        /* +5 */
    uint8_t   reserved2[2];  /* +6 */
    uint8_t   payload[];     /* +8 */
};
```

Important RF/channel messages:

| API (VA) | msg_id | Payload evidence |
|---|---:|---|
| `ar_bb_set_frequency_info` (`0x405c`) | `0x24` | copies exactly 6 bytes; receive cap 8 |
| `ar_bb_set_ap_sys_work_mode` (`0x3ab4`) | `0x3c` | 7 bytes; byte 0 = 4, byte 6 = mode |
| `ar_bb_start_bb_machine` (`0x3dd8`) | `0x3f` | 4-byte send/reply |
| `ar_bb_stop_bb_machine` (`0x3e78`) | `0x40` | 4-byte send/reply |
| `ar_bb_set_pwr_value` (`0x3fb8`) | `0x41` | 2 bytes (the two arguments) |
| `ar_bb_reload_channel_info` (`0x3f18`) | `0x42` | 4-byte send/reply |

Reply byte zero is tested for zero by these wrappers. The 6-byte frequency
structure is not proven; a plausible `u32 freq_khz` plus two byte fields is
**inference only**.

`ar_bb_recfg_slot_bw` (`0x5814`) uses `0x06010011` with a `0x24`-byte struct
(fields at `+0`, `+8`, `+0xc`, selector at `+0x1c`); frame-type and TRX wrappers
use selectors `4` and `2`.

## ICC shared memory and mailbox

Decoded from the V1 DTB (`work/gnd_extracted/dtb0.img`):

```text
/reserved-memory/icc@ICC_ADDR_START_V   compatible="icc-region"  reg=<0x83840000 0x10000>
/reserved-memory/dtb@...                compatible="cfgdtb-region" reg=<0x83820000 0x20000>
/reserved-memory/a7_rtos                compatible="ion-region"    reg=<0x8a000000 0x5e00000>
/reserved-memory/system_heap            compatible="ion-region"    reg=<0x90000000 0x10000000>
/icc-artosyn  compatible="artosyn,icc"  memory-region=<icc>  
    peer0: cortex-a cpu-id=0 trigger-irq=5
    peer1: cortex-a cpu-id=3 trigger-irq=5
```

CPU3 is absent from the Linux `cpus` node, consistent with the RTOS living there
(see `analysis/baseband-rtos.md`). `trigger-irq=5` suggests ICC notification via
SGI 5 (inference from the ICC properties).

Kernel evidence in `vmlinux.bin`: `artosyn,icc` (`0x6326b8`), `icc_send`/
`icc_receive` (`0x632878`/`0x632884`), `drivers/ar_icc/icc.c` / `icc_shm.c`
(`0x6ad3ce`/`0x6ad3e3`), `Icc memory setup at %pa size %pa KB` (`0x6d7a49`),
and exported `ar_icc_client_*` / `ar_icc_ftok` (`0x70acf9`+).

RTOS evidence: `icc_shm_init` (`0x300134`), `wait linux icc ok ... to init icc @
%x` (`0x401bdc`), ICC block-size/data-offset diagnostic (`0x4520d4`), Linux sync
messages (`0x41adcc`, `0x41ae00`). `boot_assist` has `boot_set_boot_args`
(`0x12394`) and `boot_load_dtb` (`0x1257c`) with strings `dtb_addr`,
`hw_version`, `a7_rtos`, `system_heap`, so the memory layout is handed to the
RTOS — the exact ICC address handoff is not fully decoded.

**Unresolved:** ICC ring header offsets, block ownership, cache maintenance, and
the mailbox interrupt handler. Only the 64 KiB reservation and peer setup are
confirmed.

## Generic `/dev/icc` ABI (`libartosyn.so`)

| Function (VA) | ioctl |
|---|---|
| `ar_icc_open` (`0x3584`) | opens `/dev/icc`, flags `2` |
| `ar_icc_send` (`0x35ec`) | `0xc0144900` (20-byte block) |
| `ar_icc_receive` (`0x3614`) | `0xc0144901` (20-byte block) |
| `ar_icc_register_msgid` (`0x3598`) | `0xc0044902` |
| `ar_icc_unregister_msgid` (`0x35b4`) | `0xc0044903` |
| `ar_icc_set_timeout` (`0x35d0`) | `0xc0044904` |

The 20-byte block has slots for flags/direction, buffer pointer, peer core,
length and msgid; register/unregister/timeout pass a 32-bit value by reference.
Field names beyond raw offsets are provisional. `ar_icc_ftok` (`0x3480`) keeps up
to 32 token-to-16-bit-ID entries.

## CEVA DSP loading (separate from the A7 baseband)

`work/fs/userapp/usr/bin/ar_dsp_bootup` is the CEVA loader: `sirius_boot_ceva`
(`0x11318`), `load_ceva_bin` (`0x1142c`), `parse_dsp_img` (`0x1158c`),
`dsp_boot` (`0x11768`), `ar_dsp_reg_init` (`0x118c0`), `ar_dsp_reset`
(`0x11a04`). It uses `/dev/mem` and `ar_ion_*`, and accepts DSP indices 0–3.

The Sky initramfs `etc/init.d/start_dsp.sh` loads up to four CEVA images, waits
for a device, then runs `ar_dsp_alg $6 $5 &`. `ar_dsp_alg` is not present in the
inspected tree. The generic path in `libartosyn.so` uses `ar_alg_cfg_dsp`
(`0x4f48`), `/dev/icc`, token `CEVA_CONFIG` (`0x77cc`) and message constant
`0x1001`.

## How RF/channel configuration reaches the RTOS

Boot-time: `run.sh` starts the RTOS with `--size0 0x8000000 --cmdline
"factory_dir=/local/factory/"`. The RTOS contains `baseband/bb_factory_cfg.json`
(`0x418138`) and keys `bb_rf_config`, `bb_sys_init_config`, `bb_chan_config`,
`bb_power_ctrl_config`, `bb_api/bb_factory_setting.c`. So
`/local/factory/baseband/bb_factory_cfg.json` is the boot-time source.
`rpc_fs.ko` and `icc_file_operation` are likely how the RTOS reads Linux files
(exact route unproven).

V1 factory values: `main_chan = 255` (automatic sweep/best band), default
7.1 ms profile (RF 5 GHz, slot bandwidth selector 4 = 20 MHz, auto MCS and
hopping), 20 MHz 5 GHz table `5735000/5770000/5805000/5839000` kHz,
`br_slot_freq_offset = 2500`, `rf_power_set = 14`.

Runtime: `libar_bb` wrapper -> `/dev/baseband` ioctl envelope -> ICC -> RTOS
`ar_bb_cmd_msg_router_thread` (`0x2e7508`) / `bb_common_cmd_handler`
(~`0x2e7720`) -> PHY/RF handlers. RTOS logs `freq_khz=%d,main_chn=%d,mode=%d`
(`0x40faec`). `libar_bb` also parses the factory JSON directly in
`ar_bb_get_ap_work_mode_from_file` (`0x4ea8`),
`ar_bb_set_ap_work_mode_from_file` (`0x512c`) and
`ar_bb_set_broadcast_cfg_from_file` (`0x5450`).

## Blockers

1. The supplied kernel is Sky's; the V1 `/dev/baseband` misc-device producer is
   unresolved.
2. Kernel ioctl handler and RTOS dispatch function addresses are not mapped.
3. ICC ring/block layout and cache synchronization are undecoded.
4. `ar_dsp_alg` is absent; only the generic ICC path can be described.
5. The 6-byte frequency payload and several reply fields need live tracing or
   more RTOS disassembly.
