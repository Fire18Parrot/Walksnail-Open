#!/bin/bash
# Build an ASan+UBSan+libFuzzer fuzzer for the EXACT LodePNG the goggles run.
#
# The root GlassesUI decodes custom OSD-font PNGs loaded from /record/userfont
# via LodePNG embedded in libmultimedia.so. That build identifies itself as
# LODEPNG_VERSION_STRING "20180611" (commit 9426bf4). This fetches that exact
# source into an isolated dir and builds tools/lodepng-fuzz/lodepng_decode_fuzzer.
#
#   tools/lodepng-fuzz/build.sh
#   tools/lodepng-fuzz/lodepng_decode_fuzzer -max_total_time=1500 corpus
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
SRC=${LODEPNG_SRC:-$HERE/src}
COMMIT=9426bf43031a3b0c37bc0c19b97448f316f5cf7e   # LodePNG 20180611
mkdir -p "$SRC"
for f in lodepng.cpp lodepng.h; do
    [ -f "$SRC/$f" ] || curl -fsSL -o "$SRC/$f" \
        "https://raw.githubusercontent.com/lvandeve/lodepng/$COMMIT/$f"
done
grep -q '"20180611"' "$SRC/lodepng.cpp" || { echo "wrong lodepng version" >&2; exit 1; }
clang++ -fsanitize=fuzzer,address,undefined -g -O1 -fno-omit-frame-pointer \
    -I"$SRC" -x c++ "$SRC/lodepng.cpp" "$HERE/lodepng_decode_fuzzer.cc" \
    -o "$HERE/lodepng_decode_fuzzer"
echo "built $HERE/lodepng_decode_fuzzer (LodePNG 20180611)"
