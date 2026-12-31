---
layout: page
title: Web mod menu
---

> Install: see [Install](install.html).

A browser-based mod menu over the USB/RNDIS link:

**http://192.168.3.100:8080/**

It runs entirely independently of the display and `GlassesUI`, so it works
while the goggles are closed.

## Features

- system status (kernel, uptime, free space)
- plugin table with **start / stop / restart**
- `/record` and `/local` file browser
- run `*.sh` scripts in the background and view their logs
- no password

## Install

`python3 tools/goggles-flash.py plugins` installs it together with the mod menu. From a
root shell on the goggles:

```sh
/local/plugins/pluginctl install /local/plugins/examples/webui --enable
/local/plugins/pluginctl start webui
```

Check `ip addr show usb0` on the goggles for the address, then open
`http://<address>:8080/`.

## Security

The server binds `0.0.0.0:8080` and can run arbitrary scripts as root. Keep it
on the USB link or a Wi-Fi network you trust, and stop it when not needed:

```sh
pluginctl stop webui
```
