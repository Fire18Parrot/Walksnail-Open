# Install OpenSnail

Step-by-step guide with screenshots and diagrams:
**[docs/install.md](docs/install.md)** (website: [Install](https://fire18parrot.github.io/OpenSnail/install.html)).

## Quick start (plugin layer, no flash writes)

1. Copy the SD kit to the card root:
   ```sh
   cp flash/modmenu-sd/plugins.tar.gz     /path/to/sdcard/
   cp flash/modmenu-sd/install-modmenu.sh /path/to/sdcard/
   ```
2. Put the card in the goggles and open a root shell (SSH or UART), then:
   ```sh
   sh /record/install-modmenu.sh
   /local/plugins/pluginctl list
   ```
3. Web mod menu: **http://192.168.3.100:8080/**
4. On-screen mod menu: hold **BACK** until the long-press opens it.

The plugin install only writes `/local/plugins` and one line in
`/local/shell/run.sh`; it does not modify the kernel, DTB, U-Boot, RTOS or the
verified boot chain.

## Menus

![On-screen mod menu](docs/images/modmenu.png)

- **UP/DOWN** move, **MIDDLE** select, **BACK** back/close.
- The stock UI repaints its OSD over the menu every few seconds (brief flicker).
- Do **not** kill or restart `GlassesUI`; stale UI threads can hold UDP port
  6222 and break the stock keys until a power cycle.

![OpenSnail architecture](docs/images/architecture.svg)

## Optional paths

- **SD boot** (no flash): boot the stock kernel with the OpenSnail initramfs and
  get a root shell. See the U-Boot recipe in
  [`analysis/sd-boot.md`](analysis/sd-boot.md).
- **Full `userapp` image** (advanced): write the padded JFFS2 image to both
  slots. Host-verified but treat as advanced; keep the stock recovery image.
  See [`flash/README.md`](flash/README.md).

## SSH / USB

The goggles expose RNDIS at `192.168.3.100`; set the host side to
`192.168.3.1/24`.

```sh
ssh root@192.168.3.100
# password: artosyn (known alpha / patched kernel)
```

If SSH is unavailable, use the 3.3 V UART at 115200 8N1 or the SD boot root
shell.

## Troubleshooting

- `/local/plugins/pluginctl doctor`
- logs: `/local/log/plugins/supervisor.log`,
  `/local/log/plugins/modmenu.log`, `/local/log/plugins/webui.log`
- stop the web UI: `/local/plugins/pluginctl stop webui`
- web UI has no authentication; keep it on the private USB link
