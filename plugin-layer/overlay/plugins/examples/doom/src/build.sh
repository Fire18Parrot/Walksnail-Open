#!/bin/sh
# Build the goggles Doom binary (static ARMv7 musl) into ../bin/doom.
#
#   ./build.sh              uses arm-linux-musleabihf-gcc (work/toolchains/... or PATH)
#   CC=my-arm-cc ./build.sh any gcc-compatible static ARM compiler
#   ./build.sh native       host build for testing (see below)
#
# The engine is doomgeneric (GPL), fetched at a pinned commit into work/doom;
# it is not vendored in this repo. Only the platform backend lives here.
#
# Host test (no goggles needed), Freedoom or your own IWAD:
#   ./build.sh native
#   DOOM_FBFILE=/tmp/fb.bin DOOM_DUMP=/tmp/f.ppm DOOM_DUMP_AT=420 \
#     DOOM_INJECT="4:0@1500,0:1@2600" ./doom-native -iwad your.wad -nosound -nomusic
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../../../.." && pwd)
PIN=e257a09527062bfb986b6e5e0780839b6cbd5b71
GEN=${DOOMGENERIC_DIR:-$ROOT/work/doom/doomgeneric}
MODE=${1:-arm}

if [ ! -d "$GEN/doomgeneric" ]; then
    mkdir -p "$(dirname "$GEN")"
    git clone https://github.com/ozkl/doomgeneric "$GEN"
    git -C "$GEN" checkout -q "$PIN"
fi
SRC=$GEN/doomgeneric

if [ "$MODE" = native ]; then
    CC=${CC:-gcc}; LIBS=-lm; OUT=$HERE/doom-native; STATIC=
else
    CC=${CC:-$ROOT/work/toolchains/arm-linux-musleabihf-cross/bin/arm-linux-musleabihf-gcc}
    LIBS=-lm; OUT=$HERE/../bin/doom; STATIC="-static -no-pie -s"
fi

OBJS="dummy am_map doomdef doomstat dstrings d_event d_items d_iwad d_loop d_main d_mode d_net f_finale f_wipe g_game hu_lib hu_stuff info i_cdmus i_endoom i_joystick i_scale i_sound i_system i_timer memio m_argv m_bbox m_cheat m_config m_controls m_fixed m_menu m_misc m_random p_ceilng p_doors p_enemy p_floor p_inter p_lights p_map p_maputl p_mobj p_plats p_pspr p_saveg p_setup p_sight p_spec p_switch p_telept p_tick p_user r_bsp r_data r_draw r_main r_plane r_segs r_sky r_things sha1 sounds statdump st_lib st_stuff s_sound tables v_video wi_stuff w_checksum w_file w_main w_wad z_zone w_file_stdc i_input i_video doomgeneric"
FLAGS="-O2 -fcommon -w -DNORMALUNIX -DLINUX -D_DEFAULT_SOURCE -DDOOMGENERIC_RESX=320 -DDOOMGENERIC_RESY=200 -I$SRC"

B=${TMPDIR:-/tmp}/doom-build-$MODE
mkdir -p "$B"
LIST=
for f in $OBJS; do
    $CC $FLAGS -c "$SRC/$f.c" -o "$B/$f.o" &
    LIST="$LIST $B/$f.o"
    # keep it to ~8 parallel jobs
    [ "$(jobs -p | wc -l)" -ge 8 ] && wait
done
$CC $FLAGS -c "$HERE/doomgeneric_walksnail.c" -o "$B/walksnail.o"
wait
$CC $STATIC -o "$OUT" $LIST "$B/walksnail.o" $LIBS
echo "built $OUT"
