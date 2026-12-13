# USB-WiFi dongle driver — net_device ABI & wext build (laptop-side)

Status: **Tasks 1–5 complete & verified (Task 5 on QEMU vexpress-a9). No
hardware touched.**
Target dongle: RTL8821AU (`2357:0120`), driven by the out-of-tree Realtek
`8812au` wext-only driver. Device kernel: **4.9.38**, vermagic
`4.9.38 SMP mod_unload ARMv7 p2v8`, MODVERSIONS off, NET_SCHED=n,
FRAME_POINTER=y, ARM_UNWIND off, **PM off**, wext present, **no
cfg80211/mac80211**, rfkill built-in.

All work is under gitignored `work/`; nothing committed. Kernel tree:
`work/kernel-src/linux-4.9.38`. Driver tree:
`work/dongle/rtl-driver/8812au-wext`. Toolchain:
`work/toolchains/arm-linux-musleabihf-cross/bin/arm-linux-musleabihf-`
(GCC 11.2.1, hard-float musl). Kernel builds need the `bc` shim on PATH
(`/tmp/claude-1000/s/647204734160/scratchpad/shimbin`); the shim's `bc`
mis-parses the GCC-version probe (`'11.2'`) but that check is non-fatal.

---

## Task 1 — eliminate CONFIG_PM symbol refs from 8812au.ko  [CONFIRMED]

Root cause was **not** Kconfig (`.config` was already PM-off). `modules_prepare`
failed on a host `dtc` link error (`multiple definition of yylloc` — GCC 10+
`-fno-common` vs old dtc). Fixed by adding `-fcommon` to `HOSTCFLAGS_DTC` in
`scripts/dtc/Makefile` (uncommitted, under gitignored `work/`).

After rebuild, `nm 8812au.ko` shows **no** `usb_autopm_*`,
`device_init_wakeup`, `pm_runtime*`, `cfg80211_*`, `wiphy_*`, or
`ieee80211*` undefined symbols. Re-verified after the Task 2 rebuild
(see below): undefined count **148**, all plain USB-core/net/timer APIs.

## Task 2 — net_device ABI layout (pahole)  [CONFIRMED]

### The mismatch
Vendor net_device (handoff / prior on-device `abiprobe` scan):
`mtu@340, flags@324, tx_queue_len@592`.
Our baseline build (NET_SCHED=n, PM off, **WIRELESS_EXT=n**, SWITCHDEV=y,
IPV6=y) measured `flags@320, mtu@336, tx_queue_len@592` and had **no**
`wireless_handlers` field at all.

### Root cause
`struct net_device` gates several fields on config symbols
(`include/linux/netdevice.h`):

| field | gated by | size |
|---|---|---|
| `wireless_handlers` + `wireless_data` | `CONFIG_WIRELESS_EXT` | +8 (before `netdev_ops`) |
| `switchdev_ops` | `CONFIG_NET_SWITCHDEV` | +4 (before `flags`) |
| `l3mdev_ops` | `CONFIG_NET_L3_MASTER_DEV` | +4 |
| `ndisc_ops` | `CONFIG_IPV6` | +4 |
| `dsa_ptr` | `CONFIG_NET_DSA` | +4 (after `flags`, before `_tx`) |

Baseline lacked `WIRELESS_EXT` (−8 vs vendor) and carried `SWITCHDEV`/`DSA`
(+8 vs vendor) → net 0 on the `flags` region but the wrong *fields*: no
`wireless_handlers`, an extra `switchdev_ops`/`dsa_ptr`. The driver's
`pnetdev->wireless_handlers = &rtw_handlers_def` (os_intfs.c:1995) and the
whole `rtw_handlers_def` table (ioctl_linux.c:12588) are `#ifdef
CONFIG_WIRELESS_EXT` — previously compiled **out** (the driver's self-define in
`osdep_service_linux.h:86` only fires on the nonexistent `CONFIG_NET_RADIO`).
Without the field, standard wext commands (`SIOCSIWESSID`, …) had no dispatch
path; only the `ndo_do_ioctl = rtw_ioctl` fallback (private ioctls) existed.

### Vendor config inference  [IPV6=y CONFIRMED via binary; rest INFERRED]
The vendor uImage (`work/kernel-abi/kernel-mtd13.img`, "Sirius", built
2022-07-28, **KALLSYMS=n**) contains IPv6 rodata strings —
`IPv6 Hop-by-Hop Option [RFC1883]` @0x3d0022, `if_inet6` @0x712892,
`csum_ipv6_magic` @0x3a1781, `udplite`, `IPv4/IPv6` — all in the kernel text
region → **vendor `IPV6=y`** (so `ndisc_ops` stays). It has **no** switchdev /
`dsa_` strings. With IPv6 present, reaching `flags@324` (net +4 = +8 wireless
−4) forces **`NET_SWITCHDEV=n`** (which cascades `NET_DSA` off in this tree;
`NET_DSA` depends on `NET_SWITCHDEV`). `NET_L3_MASTER_DEV=n` (default, unlikely
on an FPV kernel). => **case A**: `WIRELESS_EXT=y, SWITCHDEV=n, DSA=n, IPV6=y`.

### Config fix applied  [CONFIRMED]
`net/wireless/Kconfig` edited to give `config WIRELESS_EXT` a prompt (mainline
4.9 has it promptless, selected only by a few PCMCIA drivers). Then
`scripts/config --enable WIRELESS_EXT --disable NET_SWITCHDEV` +
`olddefconfig`. Resulting `.config`: `CONFIG_WIRELESS_EXT=y`,
`# CONFIG_NET_SWITCHDEV is not set`, `CONFIG_IPV6=y`,
`# CONFIG_NET_L3_MASTER_DEV is not set`, `# CONFIG_NET_SCHED is not set`,
PM symbols all unset. `NET_DSA*` dropped by the cascade (switch-hardware
drivers, irrelevant here). `CONFIG_CFG80211=m` remains — it only defines
`CONFIG_CFG80211_MODULE` in autoconf (not bare `CONFIG_CFG80211`), adds **no**
net_device field, and the driver has zero bare-`CONFIG_CFG80211` usage, so it
does not affect the ABI or the module (vendor has no cfg80211; noted as a
residual config difference, harmless).

### Measured layout after fix  [CONFIRMED — pahole]
`modules_prepare` (autoconf now `#define CONFIG_WIRELESS_EXT 1`), then
`net/core/dev.o` rebuilt with `KCFLAGS=-g`, `pahole -C net_device`:

```
wireless_handlers @300   wireless_data @304   netdev_ops @308
ethtool_ops @312         ndisc_ops @316       header_ops @320
flags @324   priv_flags @328   mtu @340
(no switchdev_ops, no dsa_ptr)   atalk_ptr @452  ip6_ptr @464
ieee80211_ptr @472       dev_addr @484
_tx @576 (64-aligned)    num_tx_queues @580  qdisc @588  tx_queue_len @592
struct device @672 (size 248, PM off)         total size 1088
```

**Matches vendor: flags@324 ✓  mtu@340 ✓  tx_queue_len@592 ✓.**
**`wireless_handlers` offset = 300** (the value Task 2 must report).
`dev_addr@484` / `ieee80211_ptr@472` are unchanged from baseline (case A nets
0 from `atalk_ptr` onward: +8 wireless −4 switchdev −4 dsa = 0).

### Driver rebuild + re-verification  [CONFIRMED]
`make clean && make ARCH=arm CROSS_COMPILE=… KSRC=… -j8` → `8812au.ko`
(2351488 bytes). Verified:
- `rtw_handlers_def` **defined** (D @0x126c), `rtw_handlers` (standard array,
  d @0x1278), `rtw_private_handler`, `rtw_private_args`,
  `rtw_get_wireless_stats`, and all `rtw_wx_*` handlers compiled in → the
  kernel wext dispatch (`get_handler` → `wireless_process_ioctl`) can now route
  `SIOCSIW*` to the driver.
- vermagic `4.9.38 SMP mod_unload ARMv7 p2v8`, license=GPL.
- ELF32 REL, Machine ARM.
- **148 undefined symbols**, none PM/cfg80211/wiphy/regulatory/ieee80211.

### Evidence
- pahole dump: `/tmp/opencode/net_device_task2.txt` (baseline: `net_device.txt`)
- build logs: `/tmp/opencode/{mp3.log, devo2.log, drv-build2.log}`
- config backup: `/tmp/opencode/config.before-task2`
- vendor kernel: `work/kernel-abi/kernel-mtd13.img`

---

## Task 3 — cross-built AP userspace (static ARM, in `work/dongle/out/`)  [CONFIRMED]

All sources fetched, sha256-recorded, **read before building**, kept in
`work/dongle/src/` (untrusted-input rule). Toolchain: the same
`arm-linux-musleabihf-` cross GCC (hard-float musl).

### Build decisions (why these, not the defaults)

- **hostapd 2.6 + rtl871xdrv patch** from `pritambaral/hostapd-rtl871xdrv`
  (`patch -Np1 -i rtlxdrv.patch` from the hostapd-2.6 root, zero rejects,
  `CONFIG_DRIVER_RTW=y`). The vendor tarball's bundled hostapd is the same
  2.x line; the standalone patch applies cleanly and is auditable.
- **wpa_supplicant 2.12.2** (w1.fi) with a hand-written minimal `.config`:
  `CONFIG_DRIVER_WEXT=y`, `CONFIG_IEEE8021X_EAPOL=y` (4-way handshake is
  EAPOL-Key even for PSK), `CONFIG_CTRL_IFACE=unix`, `CONFIG_TLS=internal` +
  `CONFIG_INTERNAL_LIBTOMMATH=y` (bundled `src/tls/libtommath.c` amalgamation;
  the musl sysroot has neither OpenSSL nor `-ltommath`), `CONFIG_BACKEND=file`.
  **No** nl80211/libnl/dbus/WPS/SAE/HS20 — the device has no cfg80211.
  `nm` confirms **0** nl80211/libnl symbols and full `wpa_driver_wext_*` set.
- **dnsmasq 2.90** for DHCP + DNS catch-all. Its `bld/pkg-wrapper` feature
  probes only fire when `config.h` has `#define HAVE_X` or `COPTS` carries the
  flag; with a clean `config.h` and empty-ish `COPTS` every optional backend
  (dbus/idn/conntrack/lua/dnssec/nftset/ubus) is compiled out. `dnssec.c` is
  fully gated on `HAVE_DNSSEC`. Result: no external libs, no pkg-config needed.
- **`-no-pie` everywhere** (`EXTRA_CFLAGS`/`COPTS` for compiles, `LDFLAGS` for
  the link). The musl toolchain links **static-PIE by default**, and kernel
  4.9.38 `fs/binfmt_elf.c` loads ET_DYN with a `load_bias` but **applies no
  dynamic relocations** (`reloc_func_desc` only feeds `ELF_PLAT_INIT`/core
  notes) — a static-PIE's R_ARM_RELATIVE GOT entries would never be fixed up.
  Vendor userland is ET_EXEC; `-no-pie` matches. hostapd's `DRV_AP_LDFLAGS`
  is empty for RTW, so the `LDFLAGS` override loses nothing.
- **Ioctl remap on the hostapd side**: `driver_rtl.h`
  `RTL_IOCTL_HOSTAPD` changed from `(SIOCIWFIRSTPRIV + 28)` (0x8BFC) to
  `(SIOCDEVPRIVATE + 2)` (0x89F2) with an explanatory comment. Verified in the
  final binary: `rtl871x_hostapd_ioctl` does `ldr r1, [pc, #56] ; 3d974` →
  `.word 0x000089f2` → `bl ioctl`, and **no** 0x8bfc immediate remains.
- **Float ABI**: our binaries are hard-float (`Tag_ABI_VFP_args: VFP
  registers`), matching vendor `GlassesUI` (glibc armhf, interpreter
  `/lib/ld-linux-armhf.so.3`). The vendor UI contains **9222 VFP
  instructions** (`vadd.f16`, `vmov.f16`, …) and runs on the device, proving
  the live kernel has VFP enabled (the `kernel-src` `.config` with
  `CONFIG_VFP is not set` is the QEMU bring-up stub's, not the device's).
  `kernel_artosyn.img` / `kernel-mtd13.img` carry no IKCONFIG, so this is
  proven behaviourally, not from a config blob.

### Artifacts (`work/dongle/out/`, all stripped)

| Binary | Size | Type | Key verification |
|---|---:|---|---|
| `hostapd` | 411324 | ELF32 EXEC, static, stripped | `rtl871x_*` ops present; 0x89f2 ioctl; no 0x8bfc |
| `hostapd_cli` | 95692 | ELF32 EXEC, static, stripped | — |
| `wpa_supplicant` | 702196 | ELF32 EXEC, static, stripped | `wpa_driver_wext_*` set; 0 nl80211/libnl syms |
| `wpa_cli` | 129204 | ELF32 EXEC, static, stripped | — |
| `wpa_passphrase` | 91708 | ELF32 EXEC, static, stripped | portal passphrase→PMK helper |
| `dnsmasq` | 439948 | ELF32 EXEC, static, stripped | `dhcp_*` syms; no dynamic section |

All six: `readelf -h` → **EXEC** (not DYN), `readelf -d` → **no NEEDED**
(no dynamic section). SHA-256s: table in the Task 4 section below; build logs
`/tmp/opencode/{hostapd-build3,wpa-build,dnsmasq-build}.log`.

### Evidence
- hostapd config: `work/dongle/src/hostapd-2.6/hostapd/.config`
- remap: `work/dongle/src/hostapd-2.6/src/drivers/driver_rtl.h`
- wpa config: `work/dongle/src/wpa/wpa_supplicant/.config`
- pahole dump: `/tmp/opencode/net_device_task2.txt` (baseline: `net_device.txt`)
- vendor kernel: `work/kernel-abi/kernel-mtd13.img`

---

## Task 4 — captive-portal AP→STA flow (plugin `usbwifi` v0.2)  [CONFIRMED, laptop-side]

Assets in `plugin-layer/overlay/plugins/examples/usbwifi/`:
`portal.c` + `portal.html` (page), `ap-up.sh`, `apply-creds.sh`, hooks in
`start.sh`/`plugin.conf`/`usbwifi.env.example`/`README.md`. Every
device-executing line is marked `# DEFER: runs on device`. Nothing here ran
on the goggles.

### Device rootfs facts (from `kernel_artosyn.img` initramfs)  [CONFIRMED]
Extracted to `/tmp/opencode/device-initramfs` (uImage `ih_size` @0x12,
legacy-LZ4 `\x02\x21\x4c\x18`, 465 entries; decoder pattern from
`tools/patch-kernel-root.py`).
- Live system **is** the initramfs: `rcS` mounts userapp at `/local` and runs
  `/local/shell/run.sh`; **no switch_root**. `/tmp` is **tmpfs** (unix sockets
  for wpa ctrl OK), `/record` is the SD mount.
- busybox (~2015 build): has `udhcpc`, `dnsd`, `inetd`, `ip`, `ifconfig`,
  `wget`, `flock`, `setsid`, `killall`, `pidof`, `awk`, `sed`, `tail`, `tee`.
  **No `httpd`, no `udhcpd`, no `iptables`** → the portal had to be a custom
  server, and DHCP had to be dnsmasq (not udhcpd).
- `/etc/passwd` has **only root** → dnsmasq must run `--user=root --group=root`
  (its default `nobody` does not resolve).
- `/etc/udhcpc.script` present (sets IP/routes/resolv.conf) → vendor STA
  pattern is `udhcpc -b -i wlan0 -s /etc/udhcpc.script -x lease:300 &`
  (from `/etc/init.d/start_usbwifi.sh`).
- Vendor `start_usbwifi.sh` insmods `cfg80211/mac80211/8188fu` — those modules
  are **not** in `/local/mod` (only arc4/arotp/crypto/rtc/etc.), so the vendor
  WiFi path is dead on this firmware; our wext-only 8812au.ko is the way.
- No `/etc/resolv.conf` in the initramfs; the udhcpc script recreates it.

### Portal server design (`portal.c`, ~460 lines)  [CONFIRMED]
Single-process, static, no libs, HTTP/1.0, `Connection: close`:
- `GET /` and **catch-all** → `portal.html` (captive-portal probes like
  `/hotspot-detect.html` pop the login sheet).
- `GET /status` → the status file (plain text).
- `POST /apply` → parse `ssid`/`pass`/`hidden` form (urldecoded), validate
  **strictly printable ASCII 0x20–0x7E**, SSID 1–32, pass ≤64 → write
  `creds.env` **atomically** (tmp+rename) → `fork`+`execv` apply script with
  the creds path as `$1`.
- Validation charset choice: no control chars → line-based `sed` parsing of
  creds.env stays safe, and `%0a` injection is rejected with 400.
- **Ordering fix found in review**: the fork now happens *after* the 200 is
  sent — `apply-creds.sh` stops the AP stack (which kills the portal), and a
  fork-before-response would race the answer away. Accepted fds get
  `FD_CLOEXEC` so the exec'd script never inherits the client socket.
- Bugs found & fixed during native smoke testing: missing `ctype.h`;
  `field()` malloc off-by-one; unformatted `%s` in the error page; a
  **phase-2 deadlock** (body bytes slurped in phase 1 were re-read → POST
  hang); `/status` empty body when the file is missing; `field()` counting
  `=` into the value length (trailing `&` on every field).
- Smoke test (native gcc, 15 checks): GET/catch-all/status, valid POST with
  `&`/`@`/space in values, `hidden=1`, open network, 33-char SSID→400,
  missing ssid→400, newline injection→400, PUT→404, apply-script invoked.
  ARM build (`-Os -static -no-pie -Wall -Wextra`): **zero warnings**.

### Orchestration (`ap-up.sh`, `apply-creds.sh`, `start.sh` hook)  [AUTHORED]
- `ap-up.sh [up|stop|status]`: idempotent. Resolves binaries from `bin/` or
  `/record/usbwifi/bin`, module from `8812au.ko`/`/record/usbwifi`, waits ≤20 s
  for a `wlan*`, configures `192.168.77.1/24`, generates the hostapd conf
  (`driver=rtl871xdrv`, open, `wme_enabled=1`), starts hostapd + dnsmasq
  (`--address=/#/<ip>` catch-all, DHCP .100–.200) + portal on :80.
  **Daemon pidfile semantics**: hostapd `-B -P` and dnsmasq (fork+setsid+fork,
  pidfile after the final fork — verified in `src/dnsmasq.c:607-639`) both
  daemonize, so `$!` is useless; each daemon's own pidfile is authoritative.
  `stop` also kills leftover STA-side `wpa_supplicant`/`udhcpc` so a failed
  rejoin can't block the AP from coming back.
- `apply-creds.sh [creds]`: parses creds.env with `sed 's/^PREFIX=//p'`
  (everything after the **first** `=`; values may contain `=`,`&`,quotes,
  backslashes — verified against hostile fixtures), escapes `"`/`\` for
  wpa_supplicant.conf, generates a **wext** conf (`driver=wext` — the string
  is registered at `src/drivers/driver_wext.c:2392`; nl80211 not compiled in),
  `ifconfig up` (wext ioctls need IFF_UP — vendor does the same), starts
  `wpa_supplicant -B -P` (pidfile written post-fork by `os_daemonize`), then
  the vendor udhcpc pattern, waits ≤25 s for a lease (awk handles both
  `inet addr:` and `inet` output formats), publishes success/failure to
  `status.txt`. On failure it leaves wpa_supplicant retrying; `start.sh` then
  falls back to the setup AP.
- `start.sh` hook: `USBWIFI_AP=1` (default) + `USBWIFI_REJOIN=1` (default).
  AU-class VID:PIDs (`0bda:8812/881a/0820/0821/8821`, `2357:0120/0103/010c`)
  → rejoin saved creds if present, else `ap-up.sh`. Rejoin failure falls back
  to the AP. The devourer path (`USBWIFI_DRIVER`) is unchanged and only runs
  when the AP flow did not take the dongle. `plugin.conf` bumped to 0.2.0
  (manifest is line-parsed by `manifest_get`, description text is safe).

### Artifact: `portal` binary
| Binary | Size | Type | Verification |
|---|---:|---|---|
| `portal` | 62556 | ELF32 EXEC, static, stripped, `-no-pie` | no NEEDED, no undefined syms, zero-warn build |

SHA-256 (`work/dongle/out/`): portal
`5371550641b488217f348cbf8e367424b38bb8127dcdfbee8bd442dff126857c`,
hostapd `11d5d61eabaed2de0cb1b1e4f0a84ddbd7d7c068cad5d51a677d095b82d4b974`,
hostapd_cli `a3d5b6941c0c5dcbae3a59f86610df3f62afd208363bddcf1856b1c475cfb32a`,
wpa_supplicant `c45fedea5cc051b3607fba9e7571e8e74d429dc207015f0f14327e58d396e961`,
wpa_cli `efb35113bb414ddbcb37c93613859deb127375ca46d81baecb5b58e7521804ff`,
wpa_passphrase `2b617b4108e7ac91b3d79efc9186df6adc62670241cd64ced70df1dca8020b1f`,
dnsmasq `eeb532da638ddec299cef6014892ca6c2bd189fe3f92f6f9a592d21cd7d72491`,
devourer-rx `76a806ca43aac2d8a807f86f79586b0563f8a35b30ff7d32702c6a78400bc1dd`;
wext `8812au.ko` (final, QEMU-tested): `dd5513ef80539d5ab1db9e9c1045875f5292c365226f982ce8ffa9536bd0133a`
(superseded apcs-gnu build `17da6fe9…9ce` kept at `/tmp/opencode/8812au-wext-apcs-gnu-17da6fe9.ko.bak`).

### Evidence
- portal source/page: `plugin-layer/overlay/plugins/examples/usbwifi/`
- initramfs extract: `/tmp/opencode/device-initramfs/` (465 entries)
- smoke-test harness: `/tmp/opencode/portal-test-dir/` (native, 15/15 pass)
- parse/escape fixtures: `/tmp/opencode/{parsetest.sh,creds1.env,creds2.env}`

---

## Task 5 — QEMU `insmod` load test of `8812au.ko`  [CONFIRMED]

**Result: PASS.** `insmod` returns 0, zero "Unknown symbol" lines, and the
module now also unloads cleanly (`rmmod` → 0, `usbcore: deregistering
interface driver rtl8812au`). Evidence: `/tmp/opencode/task5-run3.log`
(final build); first passing run (before the ARM_UNWIND fix) was
`/tmp/opencode/task5-run2.log` — same insmod result, but `rmmod` returned
EBUSY and lsmod showed `[permanent]`.

### Machine: vexpress-a9, not virt  [CONFIRMED]
4.9 has no QEMU `virt` support (virt came in later). Boot uses the in-tree
`vexpress-v2p-ca9.dtb`, `-m 1024` (dts declares 1 GB; 768 MB usable,
harmless). Full boot command:

```sh
timeout 180 qemu-system-arm -M vexpress-a9 -cpu cortex-a9 -m 1024 \
  -kernel work/qemu-ksrc/arch/arm/boot/zImage \
  -dtb work/qemu-ksrc/arch/arm/boot/dts/vexpress-v2p-ca9.dtb \
  -initrd work/qemu-initramfs.cpio.gz \
  -append "console=ttyAMA0,115200 panic=1" -nographic -no-reboot
```

### Kernel tree: scratch copy  [CONFIRMED]
The vendor tree `work/kernel-src/linux-4.9.38` + its `.config` are untouched;
all scratch work lives in `work/qemu-ksrc` (full tree copy). Changes vs the
vendor config: `CONFIG_ARCH_VEXPRESS=y` (+ PL011 console) to boot;
`CONFIG_AEABI=y`, `CONFIG_VFP=y` (pulls VFPv3), `CONFIG_NEON=y` — all three
required to make the boot succeed (see root causes below).
`CONFIG_KERNEL_MODE_NEON` left off (kernel itself stays soft-float).
vermagic-critical options verified intact after every `olddefconfig`:
`SMP`/`MODULE_UNLOAD`/`CPU_V7`/`ARM_PATCH_PHYS_VIRT` → vermagic
`4.9.38 SMP mod_unload ARMv7 p2v8 ` (trailing space); `THUMB2_KERNEL` stays
off (no `thumb2` token). Ground truth: in-tree `rfkill.ko`/`cfg80211.ko`
carry the exact same vermagic.

### Initramfs  [CONFIRMED]
`work/qemu-initramfs.cpio.gz`: device busybox (Thumb-2 entry 0x21e61 odd,
EABI5 hard-float, uses correct EABI `svc 0` r7 convention — boots fine on the
fixed kernel) + harness `init` script + `8812au.ko`. Harness: uname →
mount proc/sys → lsmod → `insmod` → `echo INSMOD_RC=$?` → lsmod →
`grep "Unknown symbol"` → `TASK5_RESULT=PASS|FAIL` → `rmmod` → `RMMOD_RC` →
poweroff. Note: device busybox has **no head/tail/wc applets**.

### Root cause #1 — legacy OABI syscall dispatch (SIGILL)  [CONFIRMED]
Vendor `.config` has `# CONFIG_AEABI is not set`. `arch/arm/Makefile` then
uses `-mabi=apcs-gnu` (`CFLAGS_ABI`, :106-109) → `__NR_SYSCALL_BASE` =
0x900000 in kernel-internal builds, and the kernel's own `vector_swi`
(`arch/arm/kernel/entry-common.S`, old tree) dispatched through the OABI
base: disassembly showed
`ldreq r7,[lr,#-4]; bic #0xff000000; eor r7,#0x900000`
and `.entry-common.o.cmd` carried `-mabi=apcs-gnu`. Every EABI userland
syscall hit `bad_syscall` → SIGILL. Proof at machine-code level in
`/tmp/opencode/task5-run1.log` / `hello-aeabi.log`.
**Fix:** `CONFIG_AEABI=y` in the scratch tree. Dispatch becomes
`cmp r7,#0x190; ldrcc pc,[r8,r7,lsl #2]` (r7 used directly, EABI convention);
hello control prints `HELLO_FROM_INIT`.

**Corollary [INFERRED]:** the vendor's *actual* build must have been EABI —
its original module was compiled `-mabi=aapcs-linux -mfpu=vfp` (matches
`CFLAGS_ABI` for AEABI=y) and the device runs EABI5 hard-float userland.
The shipped AEABI=n `.config` is a stale artifact; the device kernel's real
config is unrecoverable (extract-ikconfig on the device image fails).

### Root cause #2 — no VFP in scratch kernel (SIGILL on FP)  [CONFIRMED]
Device busybox is hard-float EABI5 with 101 NEON instructions. The scratch
config had `CONFIG_VFP` off → first FP instruction SIGILLed. **Fix:**
`CONFIG_VFP=y` + `CONFIG_NEON=y`. Boot log:
`VFP support v0.3: implementor 41 architecture 3 part 30 variant 9 rev 0`.
4.9's VFP save path covers the full D0–D31 register file.

### The `[permanent]`/EBUSY oddity → `struct module` layout (ARM_UNWIND)  [CONFIRMED]
First passing run (run2) showed lsmod `[permanent]` and `rmmod` EBUSY, even
though the `.ko` exports `cleanup_module` and `.rel.gnu.linkonce.this_module`
had two relocations: `init_module` @0xdc, `cleanup_module` @0x1a8. The kernel
prints `[permanent]` (`kernel/module.c:1020`) and rmmod returns EBUSY
(`module.c:969`) only when `mod->exit == NULL` — i.e. the 0x1a8 relocation
landed on the wrong field.

Cause: `struct module` embeds `struct mod_arch_specific arch` **between
`init` and `exit`** (`include/linux/module.h` :393 `init`, :464-471
`exit`, `arch/arm/include/asm/module.h` :26-35). With
`CONFIG_ARM_UNWIND=y`, arch contains `struct unwind_table *unwind[7]`
(`ARM_SEC_MAX`=7) → **28 bytes** inserted between `init` and `exit`.
The qemu-ksrc build (AEABI=y) picked `ARM_UNWIND=y` (Kconfig.debug:
`depends on AEABI`, `default y`; THUMB2_KERNEL also `select`s it but THUMB2
is off here), so the running kernel's struct was 28 B larger than the
module's: `init` (0xdc, before `arch`) resolved fine; `cleanup_module`
(0x1a8) landed on a list field and the real `exit` stayed NULL. The vendor
config (AEABI=n) makes ARM_UNWIND impossible → the task-2 module was built
without the unwind array.

**Proof (all offsets measured, not assumed):**
1. Rebuilt the module with `CONFIG_ARM_UNWIND=n` in the kernel tree *and*
   regenerated `include/generated/autoconf.h` via `modules_prepare` —
   `cleanup_module` relocation moved back **0x1a8** (exactly the broken
   offset). Key gotcha: the driver's `make -C $KS M=...` build takes the
   struct layout from the **kernel tree's `autoconf.h`**, not from the
   module dir's own config — flipping only the module-side config changes
   nothing (measured: offset stayed 0x1c4 until autoconf.h was regenerated).
2. Restored `CONFIG_ARM_UNWIND=y`, rebuilt → offset **0x1c4** (= 0x1a8+28),
   hash `dd5513ef…`, and the QEMU run then gave `RMMOD_RC=0`.

**Consequence for the device [INFERRED]:** the device kernel must be EABI
(see root-cause corollary) → ARM_UNWIND was almost certainly =y on device
(default when AEABI=y) → the task-2 apcs-gnu `.ko` was doubly wrong for the
device (ABI codegen *and* missing unwind array). The final EABI rebuild
(`dd5513ef…`) fixes both: built against AEABI=y + ARM_UNWIND=y scratch tree,
vermagic `4.9.38 SMP mod_unload ARMv7 p2v8 ` exact, AEABI attributes
(`Tag_CPU_arch: v7`, `Tag_THUMB_ISA_use: Thumb-2`), 149 undefined symbols,
all resolvable. **This is the module to ship to the device** (DEFER: real
insmod + `rmmod` + confirm `wlan0`).

### Final module build recipe (what produced `dd5513ef…`)  [CONFIRMED]
```sh
export PATH=/tmp/claude-1000/s/647204734160/scratchpad/shimbin:$PATH  # bc shim
KS=work/qemu-ksrc
TC=work/toolchains/arm-linux-musleabihf-cross/bin/arm-linux-musleabihf-
D=work/dongle/rtl-driver/8812au-wext
# kernel tree config: AEABI=y, VFP=y, NEON=y, ARM_UNWIND=y (default), ARCH_VEXPRESS=y
make ARCH=arm CROSS_COMPILE=$TC -C $KS olddefconfig
make ARCH=arm CROSS_COMPILE=$TC -C $KS modules_prepare   # regenerates autoconf.h
make ARCH=arm CROSS_COMPILE=$TC -C $KS M=$D clean
make ARCH=arm CROSS_COMPILE=$TC -C $KS M=$D CONFIG_RTL8812AU=m modules -j12
```
Gotchas: `CONFIG_RTL8812AU=m` must be passed explicitly (the Makefile's
kbuild branch gates on it; only the wrapper `else` branch exports it);
a `bc`-shim `ValueError: '11.2'` traceback appears but is non-fatal;
`MODPOST 0 modules` means the config gate didn't fire.

### Benign boot warnings on vexpress-a9  [CONFIRMED — none affect the test]
`GIC CPU mask not found` ×2 (DT quirk, boot continues), `smp_twd: clock not
found -2`, timer@12000 init `-22`, `amba_device_add() failed (-19)` for
memory-controller/watchdog nodes, `irq: type mismatch hwirq-75`,
`isp1760 … Scratch test failed / can't setup: -19` (isp1760 HCD absent from
the DT anyway; no USB host on vexpress → the dongle can't probe, which is
expected and irrelevant to symbol resolution/init-path testing).

### What Task 5 proves / does not prove
- **Proves:** module loads against a 4.9.38 EABI kernel with exact vermagic;
  all 149 undefined symbols resolve; the full init path runs to completion
  (`usbcore: registered new interface driver rtl8812au`, kernel tainted G);
  exit path works (`usbcore: deregistering`, rmmod 0).
- **Does not prove:** any real USB probe (no HCD/USB host in the machine
  model), RF behavior, wext ioctl handling — all DEFER (device).

### Task 5 artifacts
| File | Role |
|---|---|
| `/tmp/opencode/task5-run3.log` | final PASS + clean unload evidence |
| `/tmp/opencode/task5-run2.log` | first PASS (pre-ARM_UNWIND-fix; `[permanent]`/EBUSY) |
| `/tmp/opencode/task5-run1.log`, `/tmp/opencode/hello-aeabi.log` | AEABI SIGILL proof / control |
| `/tmp/opencode/8812au-wext-apcs-gnu-17da6fe9.ko.bak` | superseded task-2 module |
| `/tmp/opencode/initramfs-inspect/` | extracted initramfs (harness + busybox + .ko) |
| `work/qemu-ksrc/` | scratch kernel tree (.config, zImage, System.map) |
| `work/qemu-initramfs.cpio.gz` | packed initramfs |

## DEFER (needs the goggles)
- `insmod 8812au.ko` (use the EABI build `dd5513ef…`), confirm `wlan0`,
  host-vs-RNDIS swap dance, `rmmod` sanity on device.
- Live AP flow: hostapd `rtl871xdrv` bring-up, dnsmasq DHCP/DNS, portal page
  on a phone, `apply-creds.sh` STA join + lease, reboot rejoin.
- All of the above are authored and statically/QEMU-verified only.
## Task 5 addendum (2026-12-07, Claude): ARM_UNWIND must be OFF  [CONFIRMED]

The `[INFERRED]` "ARM_UNWIND was almost certainly =y on device" above is
**wrong**. Every vendor module from the device (`/local/mod/arc4.ko`,
`rtc-da9063.ko`) is `Version5 EABI` with `.gnu.linkonce.this_module` size
**0x1c0**, `init_module`@0xdc, `cleanup_module`@**0x1a8**, and no `.ARM.exidx`.
So the device kernel is EABI **with ARM_UNWIND off**. A module with `.ARM.exidx`
already failed on the device earlier (`Unknown symbol __aeabi_unwind_cpp_pr0`).
The `dd5513ef…` build imported exactly that symbol.

Fix: `work/qemu-ksrc/.config` → `ARM_UNWIND=n`, `FRAME_POINTER=y` (AEABI/VFP
kept; the old config is in the scratchpad as `qemu-ksrc.config.unwind-y`),
`modules_prepare`, rebuild the driver and zImage. New `8812au.ko`: sha256
`ae3f8d5b4a72387cc1880111b53b1d96f018fbe340809f1d6018283e7f66d62c`, this_module
0x1c0 / exit@0x1a8 (identical to vendor), no exidx, 149 UND, no unwind import.
QEMU: `INSMOD_RC=0`, `TASK5_RESULT=PASS`, `RMMOD_RC=0`
(`work/qemu-task5-nounwind.log`). This is the module on the SD card.

## Task 6 — panic on unbind: full vendor struct-layout match  [CONFIRMED offline; hardware re-test pending]

### Incident (2026-12-07, on hardware)
`devourer-rx` (launched by the usbwifi plugin because `USBWIFI_DRIVER` was set
and `USBWIFI_AP=0`) called `USBDEVFS_DISCONNECT` on the 2357:0120 dongle while
`8811au.ko` (sha `e0979526…`) was bound → `rtw_dev_remove` →
`unregister_netdev` → `net_rx_queue_update_kobjects` → `rx_queue_release` →
`kfree_call_rcu` on garbage (`e9e6a660`) → Oops 805.

### Root cause: the Task 2 layout match was incomplete
Vendor offsets read straight from `work/kernel-abi/vmImage.bin`
(load base **0x80008000**, confirmed by the panic PCs: `__call_rcu+0x28` =
`stm r5,{r2,r4}` at 0x80167f94) vs. our tree, function by function
(`netdev_unregister_kobject`, `netdev_register_kobject`, `alloc_netdev_mqs`,
`device_initialize`, skbuff.o/eth.o/usb core cross-match):

| item | vendor | ours (Task 2 config) | cause |
|---|---|---|---|
| `net_device.header_ops…real_num_rx_queues` | flags 324, padded 334, mtu 340, queues_kset 440, rx 496 | +4 (flags 328, mtu 344…) | ours `IPV6=y` → `ndisc_ops`; vendor has none |
| `net_device.nd_net`, `.dev` | 660 (4 bytes), dev 680 | 0 bytes, dev 672 | vendor `NET_NS=y` (+4, then 8-align of struct device) |
| `struct device` size / class | 240 / +216 | 256 / +228 | ours `PCI_MSI` (`msi_list`, `msi_domain`), `DMA_CMA`; vendor `PINCTRL=y` (`pins`) |
| `sk_buff.len` etc. | len 80, truesize 160 | +4 | ours `XFRM=y` (`sp`) |
| `sizeof(net_device)` | 1088 (alloc 1088+31) | 1088 | — (netdev_priv was fine) |

(Task 2's "mtu@340/flags@324" pahole was on a different config state; the
module was actually built with header_ops@324, flags@328.) So every inline
`dev->flags/mtu/type/dev_addr/…` store by the driver and every skb field access
was 4 bytes off → heap/struct corruption, surfacing at unregister.

### Fix applied to `work/qemu-ksrc` (backup `.config.before-abi2`)
`IPV6=n`, `INET_XFRM_MODE_*=n` (→ `XFRM=n`), `PCI=n` (→ no MSI), `DMA_CMA=n`,
`NAMESPACES=y NET_NS=y`, `PINCTRL=y` (made selectable in
`drivers/pinctrl/Kconfig`, original kept as `Kconfig.orig`).
Offset probe module (offsetof table in .rodata) now matches every measured
vendor offset: 23/23 (net_device, struct device). Re-running the
object-vs-vendor cross-matcher shows no remaining skb/net_device/device diffs
(residual hits are false matches of tiny functions).
`timer_list` (init_timer_key: pprev@4, flags@20), `struct mutex` (24 B, device
bus@76 both) and the driver's `net_device_ops` slots (all before the first
`#ifdef`) were checked equal. `task_struct` differs (nsproxy 936 vs 916) but
the driver only touches `current->comm/pid` in debug prints.

**HZ:** vendor `__msecs_to_jiffies` (0x8016a7b0) computes `(m+9)/10` →
**vendor HZ=100** (tree was HZ=250; old memory note said 200 — wrong). The
driver inlines `msecs_to_jiffies` for constants, so timeouts were 2.5× long.
Tree now `HZ_100`.

Rebuilt `8811au.ko` (HZ=100): sha `d14883438a019c3d3da7190b103ddfab9d15396403e2aac013d5a19ef43af214`,
vermagic unchanged, this_module 0x1c0 / exit 0x1a8, no exidx, 146 UND symbols
(old set minus `(un)register_inet6addr_notifier`). Staged with the fixed
plugin in `work/dongle/deploy-next/`.

### Plugin fix
`start.sh`: never launch `USBWIFI_DRIVER` when a kernel driver is bound to the
dongle (`kernel_bound`). `ap-up.sh`: `find_ko` picks `8811au.ko` for the
8821AU/8811AU alias ids, else `8812au.ko`. Plugin v0.3.0.

Note: the QEMU test kernel was built with the old config; module insmod tests
in QEMU need a rebuilt zImage now.

## RTL8822CU (88x2cu.ko) — probe oops and the decisive ABI fix  [CONFIRMED on hardware]

### Symptom
With the wext-only `88x2cu.ko` built against `work/kernel-src/linux-4.9.38`,
`insmod` succeeded, but the USB probe oopsed immediately after the endpoint
dump:

```
Unable to handle kernel paging request at virtual address ffffffac
PC is at rtw_drv_init+0x500/0x840 [88x2cu]
  (inlined usb_dvobj_init -> switch (pusbd->speed))
```

`ffffffac` = `0 - 0x54`, i.e. `pusbd == NULL` was dereferenced at
`offsetof(usb_device, speed)`.

### Root cause
`interface_to_usbdev()` = `container_of(intf->dev.parent, struct usb_device, dev)`.
The driver read `intf->dev.parent` at **offset 28**, but the vendor kernel's
`struct device` is **240 bytes with 8-byte alignment** (mainline
`kernel-src` config: 248 bytes, align 4), so the vendor's `usb_interface.dev`
sits at **offset 32**. The read at +28 returned 0, and `container_of`
produced NULL.

Measured vendor offsets (disassembly of two vendor-ABI modules that bound and
created `wlan0` on this exact kernel — `8811au.ko` and
`8812au-20210820/8812au.ko`):

| access | vendor | kernel-src build |
|---|---|---|
| `usb_interface.dev.parent` | `[intf+32]` | `[intf+28]` |
| `dev.driver_data` (usb_set_intfdata) | `[intf+120]` | `[intf+116]` |
| `usb_device.dev` (container_of subtract) | `0x70` | `0x70` (matched) |
| `usb_device.speed` | `+0x1c` (matched) | `+0x1c` |

`work/qemu-ksrc` (the Task 6 vendor-matched tree) already reproduces the
vendor layout exactly: `struct device` = 240 bytes, `usb_interface.dev` at
32, `driver_data` at +88 relative to `dev`. Building the driver against
`kernel-src` was the error; the driver must use `qemu-ksrc` as `KSRC`.

### Rebuild
```sh
cd work/dongle/rtl88x2cu
export KSRC=$PWD/../../qemu-ksrc
export CROSS=.../arm-linux-musleabihf-
export PATH=/home/cynyx/analogavatar/work/shimbin:$PATH
make clean && make ARCH=arm CROSS_COMPILE=$CROSS KSRC=$KSRC -j8 modules
```
Result: `88x2cu.ko` 3,924,368 B, vermagic
`4.9.38 SMP mod_unload ARMv7 p2v8 `, `this_module` init/exit at
`0xdc/0x1a8` (vendor `struct module` layout), 0 cfg80211/wiphy/inet6
references, 163 undefined symbols; the extra 18 vs the working `8811au.ko`
are standard exported `proc_*`/`seq_*`/string APIs.

### Note on proc
The earlier `__proc_create` oops (load-time) was fixed separately by making
`get_proc_net` = `NULL` (see commit/source comment in `os_dep/linux/rtw_proc.c`),
because `init_net.proc_net` is read with this tree's `struct net` layout.
Remaining `&init_net` uses only pass the pointer to kernel helpers
(`dev_get_by_name/index`), never dereference fields.

## NR_CPUS mismatch: the schedule_work()/__queue_work() oops (2026-12-12)

### Symptom
`88x2cu.ko` oopsed at the first `schedule_work()` after association:
`_raw_spin_lock+0x10/0x14` from `__queue_work+0x2a4`, called from
`rtw_xmit_queue_clear+0x68` (mlmeext_joinbss_event_callback).  Fault address
was a different garbage value each boot (0x6572202c, then an *unaligned*
0x431a9f59 -> alignment exception), so it looked like memory corruption in
`struct sta_info`.  It was not.

### Proof it is not the driver
`work/dongle/wqtest/wqtest.c` (4 KB) does only `INIT_WORK()` +
`schedule_work()` on a *static* work item and on a vmalloc'd one.  It crashed
identically, printing first:
```
wqtest: system_wq=b000c500 (&system_wq=80e03044)
wqtest: WORK_CPU_UNBOUND=16 NR_CPUS=16 sizeof(work_struct)=16
wqtest: static work=7f024444 data=ffffffe0 ...   <- work item perfectly valid
```
So the work item was fine; the crash is in the workqueue core.

### Root cause
`work/qemu-ksrc` had `CONFIG_NR_CPUS=16`; the vendor kernel has **3** (SoC has
CPU0/1/2 only).  In 4.9 `WORK_CPU_UNBOUND == NR_CPUS`, and `schedule_work()`
is `queue_work(system_wq, work)` -> `queue_work_on(WORK_CPU_UNBOUND, ...)`.
The module passed cpu=16, the kernel compared `req_cpu == 3` (false), so cpu
16 was used for `per_cpu_ptr(wq->cpu_pwqs, cpu)` -> out-of-bounds per-cpu
offset -> bogus `pool`/`pwq` -> `_raw_spin_lock()` on garbage.  Crash
registers showed `r8 = 0x10` (our cpu argument) every time.

### Evidence for the vendor value = 3
`work/kernel-abi/vmImage.bin` is the uncompressed kernel with text base
`0x80008000`.  `__queue_work` is at `0x8012d850` (file offset `0x125850`),
and at `+0x4c` it contains `cmp r8, #3` (`0xe3580003`), i.e.
`if (req_cpu == WORK_CPU_UNBOUND) cpu = raw_smp_processor_id();` with
WORK_CPU_UNBOUND = 3.

### Fix
```
work/qemu-ksrc/.config:                      CONFIG_NR_CPUS=3
work/qemu-ksrc/include/generated/autoconf.h: #define CONFIG_NR_CPUS 3
```
Rebuild; `rtw_xmit_queue_clear` now emits `mov r0, #3` before
`bl queue_work_on`.  This also fixes every other per-cpu / `for_each_possible_cpu`
use in out-of-tree modules (8812au/8811au builds should be redone too).
`work/dongle/wqtest` is the 1-command regression test for it.

### UART transfer note
Small payloads (a few KB, xz + uuencode + `busybox uudecode` here-doc) work.
The 1.2 MB uuencoded driver kept stopping after 79 lines / 3555 bytes decoded
(`uudecode: short file`) regardless of pacing or echo; also `busybox uudecode`
must be called via `busybox` (no applet symlink), and `stty sane` on the *host*
must be avoided (host echo feeds the device prompt back -> `/tmp: Permission
denied` loop; keep host `stty -F /dev/ttyUSB0 raw -echo`).  Use the RNDIS SSH
link for the 3.9 MB module.

## CONFIG_WEXT_PRIV ABI mismatch (SIOCGIWSTATS crash)

### Symptom
A freshly started `wpa_supplicant` sometimes oopses the vendor kernel:

```
PC is at iw_handler_get_iwstats+0x20/0x8c
LR is at get_wireless_stats+0x2c/0x74
r0 : ffffffff  r1 : ffffffff  r3 : 7f0b76c0
Kernel panic - not syncing: Fatal exception
```

`iw_handler_get_iwstats` (net/wireless/wext-core.c) does
`stats = get_wireless_stats(dev); if (stats) memcpy(...)`.  The crash is the
`ldr [r1,#4]` with `r1 = 0xffffffff`: `dev->wireless_handlers->get_wireless_stats(dev)`
returned `-1`.

### Root cause
`struct iw_handler_def` is conditionally laid out:

```
struct iw_handler_def {
	const iw_handler *standard;
	__u16 num_standard;
#ifdef CONFIG_WEXT_PRIV
	__u16 num_private;
	__u16 num_private_args;
	const iw_handler *private;
	const struct iw_priv_args *private_args;
#endif
	struct iw_statistics *(*get_wireless_stats)(struct net_device *dev);
};
```

Vendor kernel: `get_wireless_stats` at **0x14** (e.g.
`80613888: e5933014  ldr r3,[r3,#20]` in `vmImage.bin`) => built with
`CONFIG_WEXT_PRIV=y`.

`work/qemu-ksrc` had it **unset**, so the rebuilt `88x2cu.ko` had a 12-byte
`rtw_handlers_def` (`get_wireless_stats` at +8).  The kernel read +0x14, which
lands in the neighbouring `rtw_handlers[]` array, and called a WEXT `dummy`
handler that returns `-1`.  `iw_handler_get_iwstats` then dereferenced it.

Association/scan/data path use `standard` (+0) and are unaffected, which is
why the dongle worked despite the bug; only `SIOCGIWSTATS` (wpa_supplicant
stats query on some start paths) crashed.

### Fix
```
work/qemu-ksrc/.config:                      CONFIG_WEXT_PRIV=y
work/qemu-ksrc/include/generated/autoconf.h: #define CONFIG_WEXT_PRIV 1
```
Rebuild.  Check: `readelf -s 88x2cu.ko | grep rtw_handlers_def` must show
size 24 (get_wireless_stats at 0x14), not 12.  Also rebuild 8812au/8811au.

### Side notes
- The panic handler reboot does **not** work on this board: the kernel prints
  `Rebooting in 10 seconds..` then `Reboot failed -- System halted`, so a
  panic still needs a physical power cycle.  (`/proc/sys/kernel/panic` is set
  to 10 by start.sh anyway.)
- Never `pluginctl restart usbwifi` while a supplicant is associated: the
  teardown/re-start raced into this crash.  Cold boot is the safe path.
