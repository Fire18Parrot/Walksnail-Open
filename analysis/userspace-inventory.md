# V1 userspace and module inventory

Generated from `work/fs/userapp`. ELF objects and boot scripts are listed;
`.dynsym`/`.symtab` are symbol counts (0 means stripped or absent).

## `work/fs/userapp/usr/bin`

| File | Bytes | Type | .dynsym | .symtab |
|---|---:|---|---:|---:|
| `fpv_ldy` | 4021772 | EXEC | 4144 | 0 |
| `dbclient` | 625040 | EXEC | 0 | 0 |
| `test_hid_service` | 374192 | EXEC | 247 | 0 |
| `ar_fpv_upgrade` | 272888 | EXEC | 830 | 0 |
| `dbus-daemon` | 159064 | EXEC | 357 | 0 |
| `logd` | 127080 | EXEC | 564 | 0 |
| `fpv_no_signal_bg` | 112464 | EXEC | 183 | 0 |
| `pin_share_dump` | 90764 | EXEC | 31 | 0 |
| `lowdelay_net` | 85732 | EXEC | 300 | 0 |
| `lowdelay` | 62632 | EXEC | 199 | 0 |
| `bb_match` | 62160 | EXEC | 324 | 0 |
| `mergeUserConfig2sdk` | 41304 | EXEC | 163 | 0 |
| `fpv_grd_service` | 35116 | EXEC | 184 | 0 |
| `fpv_inf_test` | 34980 | EXEC | 189 | 0 |
| `dosfsck` | 33804 | EXEC | 46 | 0 |
| `ar_dbg_service` | 30768 | EXEC | 160 | 0 |
| `fsck.exfat` | 26628 | EXEC | 43 | 0 |
| `gdbus` | 24544 | EXEC | 115 | 0 |
| `mkfs.exfat` | 23232 | EXEC | 40 | 0 |
| `logcat` | 20496 | EXEC | 94 | 0 |
| `dbus-send` | 18328 | EXEC | 79 | 0 |
| `boot_assist` | 17488 | EXEC | 122 | 0 |
| `pin_share_config` | 17068 | EXEC | 32 | 0 |
| `dbus-monitor` | 16708 | EXEC | 73 | 0 |
| `test_framebuffer` | 15580 | EXEC | 82 | 0 |
| `fpv_beep_service` | 12416 | EXEC | 72 | 0 |
| `ar_logcat` | 11420 | EXEC | 71 | 0 |
| `test_pwm` | 10608 | EXEC | 54 | 0 |
| `fpv_type` | 10364 | EXEC | 50 | 0 |
| `bb_cfg` | 10068 | EXEC | 71 | 0 |
| `ar_dsp_bootup` | 9984 | EXEC | 65 | 0 |
| `gpio_config` | 9220 | EXEC | 36 | 0 |
| `test_otp` | 8016 | EXEC | 59 | 0 |
| `system_time_sync` | 7916 | EXEC | 56 | 0 |
| `dump_mem` | 7468 | EXEC | 39 | 0 |
| `dump_dspmsg` | 7288 | EXEC | 50 | 0 |
| `load_mem` | 6936 | EXEC | 40 | 0 |
| `icc_file_operation` | 6404 | EXEC | 44 | 0 |
| `log` | 5884 | EXEC | 38 | 0 |
| `rtcmd` | 5868 | EXEC | 36 | 0 |
| `ar_wdt_service` | 5380 | EXEC | 41 | 0 |
| `ar_display_ctl` | 4660 | EXEC | 33 | 0 |
| `dbus.conf` | 1377 | file | 0 | 0 |
| `test.json` | 380 | file | 0 | 0 |

## `work/fs/userapp/usr/sbin`

| File | Bytes | Type | .dynsym | .symtab |
|---|---:|---|---:|---:|
| `dropbear` | 659016 | EXEC | 0 | 0 |

## `work/fs/userapp/usr/lib`

| File | Bytes | Type | .dynsym | .symtab |
|---|---:|---|---:|---:|
| `libgio-2.0.so` | 997588 | DYN | 2862 | 0 |
| `libgio-2.0.so.0` | 997588 | DYN | 2862 | 0 |
| `libgio-2.0.so.0.5200.3` | 997588 | DYN | 2862 | 0 |
| `libglib-2.0.so` | 822880 | DYN | 1867 | 0 |
| `libglib-2.0.so.0` | 822880 | DYN | 1867 | 0 |
| `libglib-2.0.so.0.5200.3` | 822880 | DYN | 1867 | 0 |
| `libdbus-1.so` | 245900 | DYN | 636 | 0 |
| `libdbus-1.so.3` | 245900 | DYN | 636 | 0 |
| `libdbus-1.so.3.14.6` | 245900 | DYN | 636 | 0 |
| `libmultimedia.so` | 224944 | DYN | 471 | 0 |
| `libgobject-2.0.so` | 216196 | DYN | 625 | 0 |
| `libgobject-2.0.so.0` | 216196 | DYN | 625 | 0 |
| `libgobject-2.0.so.0.5200.3` | 216196 | DYN | 625 | 0 |
| `librsface.so` | 213460 | DYN | 603 | 0 |
| `libmedia_base.so` | 180748 | DYN | 1125 | 0 |
| `libarcast_client.so` | 160404 | DYN | 783 | 0 |
| `libexpat.so` | 93892 | DYN | 119 | 0 |
| `libexpat.so.1` | 93892 | DYN | 119 | 0 |
| `libexpat.so.1.6.8` | 93892 | DYN | 119 | 0 |
| `libcam_tuning_server.so` | 90172 | DYN | 86 | 0 |
| `libLogcat_Tool_Sets.so` | 87032 | DYN | 466 | 0 |
| `libarbroker.so` | 85608 | DYN | 496 | 0 |
| `libpcre.so` | 76300 | DYN | 61 | 0 |
| `libpcre.so.1` | 76300 | DYN | 61 | 0 |
| `libpcre.so.1.2.8` | 76300 | DYN | 61 | 0 |
| `libz.so` | 74868 | DYN | 121 | 0 |
| `libz.so.1` | 74868 | DYN | 121 | 0 |
| `libz.so.1.2.11` | 74868 | DYN | 121 | 0 |
| `libar_crypto.so` | 56628 | DYN | 158 | 0 |
| `libar_bb.so` | 46092 | DYN | 168 | 0 |
| `libdbus_manager.so` | 36580 | DYN | 202 | 0 |
| `libartosyn.so` | 35152 | DYN | 183 | 0 |
| `liblowdelay_client.so` | 31376 | DYN | 189 | 0 |
| `libavp_buffer.so` | 30508 | DYN | 109 | 0 |
| `libpipeline_ctl.so` | 28032 | DYN | 168 | 0 |
| `libffi.so` | 26524 | DYN | 88 | 0 |
| `libffi.so.6` | 26524 | DYN | 88 | 0 |
| `libffi.so.6.0.4` | 26524 | DYN | 88 | 0 |
| `librt.so` | 22436 | DYN | 114 | 0 |
| `libpcrecpp.so` | 21380 | DYN | 140 | 0 |
| `libpcrecpp.so.0` | 21380 | DYN | 140 | 0 |
| `libpcrecpp.so.0.0.1` | 21380 | DYN | 140 | 0 |
| `libar_g726.so` | 20168 | DYN | 62 | 0 |
| `libaroute.so` | 19180 | DYN | 91 | 0 |
| `libar_vibe.so` | 18060 | DYN | 49 | 0 |
| `libcjson.so` | 18056 | DYN | 105 | 0 |
| `libcjson.so.1` | 18056 | DYN | 105 | 0 |
| `libcjson.so.1.7.8` | 18056 | DYN | 105 | 0 |
| `libvcodec_lib.so` | 11536 | DYN | 68 | 0 |
| `libar_fpv_mp4.so` | 11444 | DYN | 81 | 0 |
| `libgmodule-2.0.so` | 8548 | DYN | 57 | 0 |
| `libgmodule-2.0.so.0` | 8548 | DYN | 57 | 0 |
| `libgmodule-2.0.so.0.5200.3` | 8548 | DYN | 57 | 0 |
| `libar_distance_calc.so` | 8492 | DYN | 32 | 0 |
| `libremote_i2c.so` | 8148 | DYN | 45 | 0 |
| `libspi_seic.so` | 8052 | DYN | 43 | 0 |
| `libremote_audiocodec.so` | 7572 | DYN | 42 | 0 |
| `libar_gpio.so` | 6840 | DYN | 42 | 0 |
| `libar_i2c.so` | 6232 | DYN | 35 | 0 |
| `libar_g711.so` | 6000 | DYN | 39 | 0 |
| `libar_fifo.so` | 5740 | DYN | 30 | 0 |
| `libar_lancher.so` | 5344 | DYN | 39 | 0 |
| `libpcreposix.so` | 5300 | DYN | 30 | 0 |
| `libpcreposix.so.0` | 5300 | DYN | 30 | 0 |
| `libpcreposix.so.0.0.4` | 5300 | DYN | 30 | 0 |
| `libremote_codec_3106.so` | 4788 | DYN | 31 | 0 |
| `libremote_spi.so` | 4656 | DYN | 32 | 0 |
| `libfpv_ui.so` | 3960 | DYN | 27 | 0 |
| `libgthread-2.0.so` | 3496 | DYN | 21 | 0 |
| `libgthread-2.0.so.0` | 3496 | DYN | 21 | 0 |
| `libgthread-2.0.so.0.5200.3` | 3496 | DYN | 21 | 0 |
| `libar_log.so` | 2956 | DYN | 19 | 0 |

## `work/fs/userapp/mod`

| File | Bytes | Type | .dynsym | .symtab |
|---|---:|---|---:|---:|
| `arotp.ko` | 120776 | REL | 0 | 96 |
| `rpc_fs.ko` | 25616 | REL | 0 | 273 |
| `tee.ko` | 21588 | REL | 0 | 256 |
| `optee.ko` | 18324 | REL | 0 | 179 |
| `ar_pvs.ko` | 17604 | REL | 0 | 221 |
| `gcm.ko` | 16960 | REL | 0 | 155 |
| `ccm.ko` | 12588 | REL | 0 | 114 |
| `gf128mul.ko` | 11496 | REL | 0 | 90 |
| `rtc-da9063.ko` | 9200 | REL | 0 | 95 |
| `ctr.ko` | 7300 | REL | 0 | 80 |
| `seqiv.ko` | 4844 | REL | 0 | 55 |
| `ghash-generic.ko` | 4468 | REL | 0 | 49 |
| `arc4.ko` | 4172 | REL | 0 | 45 |

## `work/fs/userapp/shell`

| File | Bytes | Type | .dynsym | .symtab |
|---|---:|---|---:|---:|
| `ar_framebuffer.ko` | 19740 | REL | 0 | 199 |
| `sdhci-artosyn.ko` | 10568 | REL | 0 | 111 |
| `run.sh` | 10186 | file | 0 | 0 |
| `start_fb.sh` | 3623 | file | 0 | 0 |
| `screen_test.sh` | 1652 | file | 0 | 0 |
| `upgrade_state_check.sh` | 1211 | file | 0 | 0 |
| `gui_run.sh` | 512 | file | 0 | 0 |

