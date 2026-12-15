#!/bin/sh
# Start Doom in the foreground. Needs an IWAD in /record/doom/ (or /record/).
# Any *.wad works: doom.wad, doom1.wad, doom2.wad, freedoom1.wad, ...
#
# Extra engine arguments: put them in /record/doom/args.txt (one line), e.g.
#   -warp 1 -skill 3        (or -file mod.wad)
# The program runs from the SD card (/record/plugins/bin/doom) to save internal flash;
# a copy in the plugin's own bin/ is used if the SD one is missing.
# Never at boot: "pluginctl start" also enables autostart, so a power-cycle while this runs would
# start it again before the stock UI and radio are up. Start it by hand (mod menu) instead.
UP=$(cut -d. -f1 /proc/uptime)
if [ "$UP" -lt 90 ]; then echo "[doom] not starting during boot (uptime ${UP}s); start it from the mod menu" >&2; exit 0; fi
BIN=${PLUGIN_SD:-/record}/plugins/bin/doom
[ -x "$BIN" ] || BIN=$PLUGIN_DIR/bin/doom
[ -x "$BIN" ] || { echo "[doom] doom not found: copy it to the SD card as /record/plugins/bin/doom" >&2; exit 1; }

DDIR=/record/doom
mkdir -p "$DDIR/save" 2>/dev/null

WAD=
for w in "$DDIR"/doom2.wad "$DDIR"/doom.wad "$DDIR"/doom1.wad "$DDIR"/freedoom*.wad \
         "$DDIR"/*.wad /record/doom2.wad /record/doom.wad /record/doom1.wad /record/freedoom*.wad; do
    [ -f "$w" ] && { WAD=$w; break; }
done

if [ -z "$WAD" ]; then
    echo "[doom] no WAD found. Copy a Doom IWAD (e.g. DOOM.WAD) to the SD card as /record/doom/doom.wad" >&2
    exit 1
fi

ARGS=
[ -f "$DDIR/args.txt" ] && ARGS=$(head -n 1 "$DDIR/args.txt")

cd "$DDIR" || exit 1
echo "[doom] iwad=$WAD args=$ARGS"
# shellcheck disable=SC2086
exec "$BIN" -iwad "$WAD" -savedir "$DDIR/save" -nosound -nomusic $ARGS
