# analog

Analog FM FPV video on the goggles' own radio: runs `avlive` (from
`Walksnail-Open/tools/analog`) full screen until stopped. While it runs, digital video is off;
stopping it restores the radio registers and digital video comes back.

## Use

From the mod menu (Plugins, analog, start / stop), or:

```sh
/local/plugins/pluginctl start analog
/local/plugins/pluginctl stop analog
```

Channel: `/record/analog/args.txt`, one line `PIN SIGN [DRAW ...]`. Default `0xcdcccc62 -1`
(VTX 5917 MHz, receive LO at 5928 MHz). See the header of `avlive.c` for the other arguments.

Never stop it with `kill -9`: avlive could not restore the radio, and digital video would stay
off until a power-cycle. `stop.sh` only sends SIGTERM and waits.

## Build

The binary is not in git. Build it and copy it to the SD card as
`/record/plugins/bin/avlive` (or into the plugin as `bin/avlive`):

```sh
make -C Walksnail-Open/tools/analog avlive CC=<arm-linux-musleabihf-gcc>
```

## Status

Works on the Goggles V1, from a shell and as a plugin (start and stop from the mod menu).
