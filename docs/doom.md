---
layout: page
title: Doom
---

The `doom` plugin runs Doom (doomgeneric, GPL) on the goggles' screen with the
glass keys. It ships no game data: copy your own IWAD to the SD card as
`/record/doom/doom.wad` (or `doom2.wad`, or a free one like Freedoom), then start
it from the mod menu or `pluginctl start doom`.

UP/DOWN walk, LEFT/RIGHT turn, MIDDLE fires, MATCH uses (long press: next weapon),
BACK opens the Doom menu (long press: quit). Full notes, build steps and status:
[`plugin-layer/overlay/plugins/examples/doom/README.md`](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/plugin-layer/overlay/plugins/examples/doom/README.md).

Status: fully tested on the Goggles V1. Not tested on the Goggles X.
