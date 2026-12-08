#!/bin/bash
# Build and run the FFmpeg 4.4 (libavformat 58.76.100, same as the goggles)
# mov/mp4 demuxer fuzzer with ASan+UBSan+libFuzzer.
#
#   tools/ffmpeg-fuzz.sh build
#   tools/ffmpeg-fuzz.sh run [seconds]      # writes crashes to work/ffmpeg-fuzz/out
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SRC=$ROOT/work/ffmpeg-4.4
OUT=$ROOT/work/ffmpeg-fuzz
BIN=$OUT/target_dem_fuzzer
SEEKBIN=$OUT/target_mov_seek_fuzzer
mkdir -p "$OUT/corpus" "$OUT/out"

build() {
    cd "$SRC"
    clang -fsanitize=fuzzer,address,undefined -g -O1 -fno-omit-frame-pointer \
        -DFFMPEG_DEMUXER=mov -DIO_FLAT=1 \
        -I. -Itools -Ilibavformat -Ilibavcodec -Ilibavutil \
        tools/target_dem_fuzzer.c \
        libavformat/libavformat.a libavcodec/libavcodec.a libavutil/libavutil.a \
        -lm -lpthread -lz -o "$BIN"
    echo "built $BIN"
}

build_seek() {
    cd "$SRC"
    # The seek harness is tracked in the repo tools/ dir; stage it into the
    # (gitignored) ffmpeg tree so a clean checkout can build it.
    [ -f tools/target_mov_seek_fuzzer.c ] || \
        cp "$ROOT/tools/target_mov_seek_fuzzer.c" tools/target_mov_seek_fuzzer.c
    clang -fsanitize=fuzzer,address,undefined -g -O1 -fno-omit-frame-pointer \
        -DFFMPEG_DEMUXER=mov -DIO_FLAT=1 \
        -I. -Itools -Ilibavformat -Ilibavcodec -Ilibavutil \
        tools/target_mov_seek_fuzzer.c \
        libavformat/libavformat.a libavcodec/libavcodec.a libavutil/libavutil.a \
        -lm -lpthread -lz -o "$SEEKBIN"
    echo "built $SEEKBIN"
}

run() {
    [ -x "$BIN" ] || build
    secs=${1:-120}
    cd "$OUT"
    "$BIN" -max_len=65536 -timeout=10 -rss_limit_mb=2048 \
        -artifact_prefix=out/ -max_total_time="$secs" corpus
}

case "${1:-run}" in
    build) build ;;
    run) shift || true; run "$@" ;;
    build-seek) build_seek ;;
    seek)
        shift || true
        [ -x "$SEEKBIN" ] || build_seek
        secs=${1:-120}
        cd "$OUT"
        "$SEEKBIN" -max_len=65536 -timeout=10 -rss_limit_mb=2048 \
            -dict=mp4.dict -artifact_prefix=seek- -max_total_time="$secs" corpus
        ;;
    *) echo "usage: $0 build|build-seek|run|seek [seconds]"; exit 2 ;;
esac
