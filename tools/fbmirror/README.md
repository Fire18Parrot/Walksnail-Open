# fbmirror — goggles framebuffer over Wi-Fi

`fbmirror` mirrors the Walksnail Avatar goggles' vendor framebuffer
(`/dev/fb0`, driver `arfb`) as MJPEG/HTTP, so the goggles' screen can be
watched in a browser while the dongle is in STA mode.

Built statically for the AR9201 (armv7, musl). No external dependencies
(TooJpeg is bundled).

```
make
scp fbmirror root@<goggles>:/record/fbmirror/
```

On the goggles:

```
/record/fbmirror/fbmirror -p 8088 -r 10 -q 70 -s 2
```

- `-p` port (8088; the goggles' WebUI owns 8080)
- `-r` target frames/s
- `-q` JPEG quality
- `-s` integer downscale (1 = 1280x720 ~2 fps, 2 = 640x360 ~9 fps)
- `--info` print geometry and exit
- `--dump frame.ppm` / `--dumpjpg frame.jpg` save one frame and exit

URLs:

- `/` HTML page with the live image
- `/stream.mjpg` raw MJPEG
- `/frame.jpg` single JPEG
- `/info` current settings

The plugin `usbwifi` starts and supervises it via `fbmirror-up.sh`.

Notes:

- The visible mode is 1280x720, 32 bpp BGRA, but the row stride is 7680
  bytes (1920 px) because of line alignment. Always use
  `FBIOGET_FSCREENINFO.line_length`, never `xres * 4`.
- `yoffset` selects the current page of the 3-page (2160-line) virtual
  framebuffer; it is read on every frame.
- The daemon forks per HTTP connection. The child must **re-open** the
  framebuffer: the inherited `arfb` mmap faults after `fork()`.
- `iwstats_test` exercises `SIOCGIWSTATS`, the ioctl that crashed the vendor
  kernel when the Wi-Fi driver was built without `CONFIG_WEXT_PRIV`.
