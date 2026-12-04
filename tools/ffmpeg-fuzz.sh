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
    *) echo "usage: $0 build|run [seconds]"; exit 2 ;;
esac
