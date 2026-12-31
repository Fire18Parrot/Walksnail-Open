# Install Walksnail-Open (Goggles V1)

The full guide is **[docs/install.md](docs/install.md)**, also at
<https://fire18parrot.github.io/Walksnail-Open/install.html>.

In short, over the goggles' internal micro-USB port from a Linux PC (its USB network
address must be `192.168.3.1/24`):

```sh
python3 tools/goggles-usb-root.py check             # read-only test
python3 tools/goggles-flash.py stage /path/to/sdcard  # optional: 39.44.27, then update on the goggles
python3 tools/goggles-flash.py plugins              # mod menu, web menu and plugins
```

Then switch the goggles off and on once.

If USB root doesn't work, or you need the U-Boot console or the patched kernel, use
the [UART install](docs/install-uart.md).
