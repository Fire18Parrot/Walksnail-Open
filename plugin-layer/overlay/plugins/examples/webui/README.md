# Web mod menu

A browser UI for the goggles over the USB/RNDIS link:

```
http://192.168.3.100:8080/
```

Features:

- system status (kernel, uptime, free space)
- plugin table with **start / stop / restart**
- file browser for `/record` and `/local`
- run `*.sh` files in the background (log written to
  `/record/webui-<name>.log`)
- view logs in the browser

No display or key access is involved, so it works while the goggles are closed
and cannot disturb `GlassesUI`.

## Security

The server binds `0.0.0.0:8080` and has **no authentication**. It is intended
for the private USB/RNDIS link. Do not expose it to an untrusted network; stop
the plugin when not needed:

```sh
pluginctl stop webui
```

## Install

Already included in the plugin layer examples. On the goggles:

```sh
pluginctl install /local/plugins/examples/webui --enable
pluginctl start webui
```

Check the address of `usb0` (`ip addr show usb0`) and open
`http://<that-address>:8080/`.

## Build

```sh
cd src
make CC=/path/to/arm-linux-musleabihf-gcc
```

The shipped binary is static ARM (musl), no runtime dependencies.
