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

Channel: `/record/analog/args.txt`, one line `PIN SIGN [DRAW ...]`. Default `0x8888c862 -1`
(VTX 5917 MHz, receive LO 10 MHz above). See the header of `avlive.c` for the other arguments.

Never stop it with `kill -9`: avlive could not restore the radio, and digital video would stay
off until a power-cycle. `stop.sh` only sends SIGTERM and waits.

## Build

The binary is not in git. Build it and copy it to `bin/avlive`:

```sh
make -C Walksnail-Open/tools/analog avlive CC=<arm-linux-musleabihf-gcc>
```

## Status

avlive itself is hardware-tested from a shell; running it as a plugin is not yet tested.
