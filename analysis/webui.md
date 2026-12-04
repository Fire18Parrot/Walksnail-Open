# Web mod menu

A browser UI that runs on the goggles and is reached over the USB/RNDIS link:

```
http://192.168.3.100:8080/
```

No display, framebuffer, key, or `GlassesUI` interaction is involved, so it
works while the goggles are closed and cannot disturb the stock UI.

## Implementation

`plugin-layer/overlay/plugins/examples/webui/`:

- `src/webui.c` — single-file HTTP server, static ARM binary
- `bin/webui` — static musl ARM, 70 KB
- `plugin.conf` — `autostart=1`, order 95
- `start.sh` — `exec bin/webui`

The server:

- binds `0.0.0.0:8080` (override with `WEBUI_PORT`)
- forks one child per request
- reads plugins from `/local/plugins`, status from `/local/run/plugins`,
  autostart state from `/local/plugins/.state`
- runs plugin actions with `sh /local/plugins/pluginctl <action> <id>`
- lists `/record` and `/local`
- runs `*.sh` in the background:
  `cd <dir> && sh <name> </dev/null > <log> 2>&1 &`
- serves logs from `/record/webui-<name>.log` (or `/tmp` if `/record` is not
  writable)

## musl `stat()` on the 4.9 kernel

The static musl binary's `stat()` returns `EFAULT` on the device (`errno 14`)
for `/record` and files there — a 32-bit time64 `struct stat` mismatch with the
vendor 4.9 kernel. `statvfs`, `open`, `readdir`, `access` and `fopen` work.

The file browser therefore uses `readdir()` `d_type` for directory/file
classification and `open()` + `lseek(SEEK_END)` for sizes. Do not reintroduce
`stat()` in this binary without testing on the device.

## Security

No authentication. It is intended for the private USB/RNDIS link. Stop it when
not needed:

```sh
/local/plugins/pluginctl stop webui
```

Anyone on that link can run scripts as root, exactly like SSH.

## Deployment

Installed as a regular plugin:

```sh
/local/plugins/pluginctl install /local/plugins/examples/webui --enable
/local/plugins/pluginctl start webui
```

The plugin is included in the `userapp` image and the SD install kit.
