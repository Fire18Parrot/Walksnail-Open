#!/bin/sh
# Walksnail-Open :: Goggles X port — host build.
#
# Builds the on-device binaries with zig (https://ziglang.org, 0.13+) and packages the
# installer kit dist/gxos-x.tar.gz:
#   libkeyshim.so  LD_PRELOAD for fpv_grd_service (../overlay/plugins/keyshim/src)
#   gxmenu         on-screen menu, a Qt 4 QWS client of the stock GlassesUI (glibc armhf)
#   gxkey          test tool: send a key press the way fpv_grd_service does (static musl)
#
# No vendor files are needed: gxmenu links against stub Qt libraries generated from
# gxmenu/qt4-symbols.txt. If you have the firmware's real libraries (pulled from the
# goggles: /lib/libQtGui.so.4.8.7, /lib/libQtCore.so.4.8.7), set QT_LIB_DIR to check
# that every imported symbol exists there.
#
#   ZIG=/path/to/zig ./build.sh            -> out/ and dist/gxos-x.tar.gz
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
PL=$(cd "$HERE/.." && pwd)
ZIG=${ZIG:-zig}
OUT=$HERE/out
KIT=$OUT/gxos-x
rm -rf "$OUT"; mkdir -p "$OUT/stub" "$KIT/files/lib" "$KIT/files/bin" "$KIT/files/runtime" "$KIT/files/examples"

# 1) stub Qt libraries (soname matches the firmware's, bodies are empty)
for lib in libQtCore.so.4 libQtGui.so.4; do
    awk -v L="$lib" '$1 == L { print "void " $2 "(void) {}" }' "$HERE/gxmenu/qt4-symbols.txt" > "$OUT/stub/$lib.c"
    "$ZIG" cc -target arm-linux-gnueabihf.2.17 -shared -fPIC -nostdlib -Wl,-soname,$lib \
        -o "$OUT/stub/$lib" "$OUT/stub/$lib.c"
done

# 2) gxmenu — -z lazy is REQUIRED: with BIND_NOW the firmware's glibc 2.21 ld.so crashes
#    while relocating the program. See gxmenu/qt4abi.h for the ABI rules.
"$ZIG" c++ -target arm-linux-gnueabihf.2.17 -mcpu=cortex_a7 -O2 -fno-exceptions -fno-rtti \
    -fno-unwind-tables -fno-asynchronous-unwind-tables -nostdlib++ -Wall -Wextra \
    -I"$HERE/gxmenu" -Wl,--allow-shlib-undefined -Wl,-z,lazy -s \
    -o "$KIT/files/bin/gxmenu" "$HERE/gxmenu/gxmenu.cpp" "$OUT/stub/libQtGui.so.4" "$OUT/stub/libQtCore.so.4"
if [ -n "${QT_LIB_DIR:-}" ]; then
    NM=${NM:-llvm-nm}
    $NM -D --defined-only "$QT_LIB_DIR"/libQtGui.so.4* "$QT_LIB_DIR"/libQtCore.so.4* | awk '{print $NF}' | sort -u > "$OUT/qt.syms"
    awk '!/^#/ && NF == 2 {print $2}' "$HERE/gxmenu/qt4-symbols.txt" | sort -u | comm -23 - "$OUT/qt.syms" > "$OUT/missing"
    [ ! -s "$OUT/missing" ] || { echo "ERROR: symbols missing from the firmware Qt:"; cat "$OUT/missing"; exit 1; }
    echo "ok  Qt symbols checked against $QT_LIB_DIR"
fi

# 3) keyshim (freestanding, raw syscalls) and its on-device self-test. The test build uses
#    its own ports and control files, so it can run while the real shim and menu are live.
KS=$PL/overlay/plugins/keyshim/src
SHF="-target arm-linux-gnueabihf -mcpu=cortex_a7 -marm -nostdlib -shared -fPIC -O2 -ffreestanding \
     -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables -Wl,-z,lazy -s -Wall -Wextra"
# shellcheck disable=SC2086
"$ZIG" cc $SHF -o "$KIT/files/lib/libkeyshim.so" "$KS/keyshim.c"
# shellcheck disable=SC2086
"$ZIG" cc $SHF -DUI_PORT=16222 -DMIRROR_PORT=16223 '-DGRAB_FILE="/tmp/keygrab.test"' '-DRESERVE_FILE="/tmp/keyreserve.test"' \
    -o "$OUT/libkeyshim-test.so" "$KS/keyshim.c"
"$ZIG" cc -target arm-linux-gnueabihf.2.17 -mcpu=cortex_a7 -O2 -s -Wl,-z,lazy \
    -DUI_PORT=16222 -DMIRROR_PORT=16223 -o "$OUT/shimtest" "$KS/shimtest.c"

# 4) gxkey
"$ZIG" cc -target arm-linux-musleabihf -mcpu=cortex_a7 -static -O2 -s -Wall -Wextra \
    -o "$KIT/files/bin/gxkey" "$HERE/gxkey/gxkey.c"

# 5) installer kit: device scripts + the unchanged plugin runtime + the hello example
cp "$HERE"/device/grd.sh "$HERE"/device/menu.sh "$HERE"/device/plugins.sh "$HERE"/device/pluginctl "$KIT/files/"
cp "$PL"/overlay/plugins/lib.sh "$PL"/overlay/plugins/pluginctl "$PL"/overlay/plugins/supervisor.sh "$KIT/files/runtime/"
cp -R "$PL"/overlay/plugins/examples/hello "$KIT/files/examples/"
cp "$HERE"/install.sh "$HERE"/uninstall.sh "$KIT/"
cp "$HERE"/KIT-README.txt "$KIT/README.txt"
cp "$OUT/libkeyshim-test.so" "$OUT/shimtest" "$KIT/files/"
(cd "$KIT" && find files install.sh uninstall.sh -type f | sort | xargs shasum -a 256 > SHA256SUMS)
mkdir -p "$HERE/dist"
COPYFILE_DISABLE=1 tar --format ustar -C "$OUT" -czf "$HERE/dist/gxos-x.tar.gz" gxos-x
(cd "$HERE/dist" && shasum -a 256 gxos-x.tar.gz > gxos-x.tar.gz.sha256)
ls -l "$KIT/files/bin" "$KIT/files/lib" "$HERE/dist"
echo "ok  kit: $HERE/dist/gxos-x.tar.gz"
