# doom

Doom on the goggles' screen, played with the glass keys. Engine:
[doomgeneric](https://github.com/ozkl/doomgeneric) (GPL). **No game data is
shipped**: bring your own IWAD, or use a free one such as Freedoom.

## Setup

1. Copy a WAD to the SD card as `/record/doom/doom.wad` (any `*.wad` in
   `/record/doom/` works; `doom2.wad`, `doom.wad`, `doom1.wad`, `freedoom*.wad`
   are tried in that order).
2. Start it from the mod menu (hold BACK, Plugins, doom, start) or:

   ```sh
   /local/plugins/pluginctl start doom
   /local/plugins/pluginctl stop doom
   ```

Optional engine arguments go on one line in `/record/doom/args.txt`
(for example `-warp 1 -skill 3` or `-file mod.wad`). Saves go to
`/record/doom/save/`. Sound is off.

## Controls

| Key | Action |
|---|---|
| UP / DOWN | forward / back |
| LEFT / RIGHT | turn |
| MIDDLE | fire (also Enter in menus) |
| MATCH | use / open door (long press: next weapon) |
| BACK | Esc / Doom menu (long press: quit) |

RECORD is deliberately unused: `fpv_grd_service` may act on it directly.

The glass keys send only tap and long-press events, never key-up, so every
event becomes a short key pulse (about 0.2 s for a tap, 0.5 s for a long press).
Tap repeatedly to keep moving.

## How it draws

Like modmenu, it paints opaque pixels into all `/dev/fb0` buffers while
`GlassesUI` keeps running underneath. The 320x200 game is integer-scaled and
centered (3x on the 1280x720 panel). The original buffers are restored on exit.
Frames are drawn every second tick by default (`DOOM_FRAMESKIP=0` draws all,
`DOOM_SCALE=2` forces a smaller image). The UI repainting its OSD over the game
can cause a brief flicker.

## Keys and the stock UI

While Doom runs it holds the key grab (`/tmp/keygrab`), so the
[`keyshim`](../../keyshim/README.md) preload keeps key presses away from
`GlassesUI`. That needs the shim to be active (installed, then one reboot). Without
it the game still works but the stock UI also reacts to the keys. modmenu will
not open over a running game.

## Build

```sh
examples/doom/src/build.sh          # ARM, into bin/doom
examples/doom/src/build.sh native   # host test build
```

## Status

Fully tested on the Goggles V1; not tested on the Goggles X. The host build (Freedoom, file framebuffer,
scripted keys) remains for testing changes without goggles.
