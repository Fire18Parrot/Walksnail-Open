#!/bin/sh
# Start Doom in the foreground. Needs an IWAD in /record/doom/ (or /record/).
# Any *.wad works: doom.wad, doom1.wad, doom2.wad, freedoom1.wad, ...
#
# Extra engine arguments: put them in /record/doom/args.txt (one line), e.g.
#   -warp 1 -skill 3        (or -file mod.wad)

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
exec "$PLUGIN_DIR/bin/doom" -iwad "$WAD" -savedir "$DDIR/save" -nosound -nomusic $ARGS
