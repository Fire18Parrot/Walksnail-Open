#!/bin/sh
# Host-side test for the iqprobe plugin binary.
#
# Builds iqprobe natively and runs it against a sparse file standing in for
# /dev/mem. A helper process keeps writing synthetic I/Q (noise + a tone) to
# 0x60680e78 and a counter to 0x60680e00 through a shared mapping, so the
# sweep must flag both as LIVE and the analyser must tell the tap from the
# counter. Also checks the crash-resume journal. Nothing on a device or in
# the repository is modified.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SRC=$ROOT/plugin-layer/overlay/plugins/examples/iqprobe/src/iqprobe.c
TMP=$(mktemp -d /tmp/iqprobe-test.XXXXXX)
PY=${PYTHON:-python3}
WPID=
cleanup() { [ -n "$WPID" ] && kill "$WPID" 2>/dev/null; rm -rf "$TMP"; }
trap cleanup EXIT HUP INT TERM
fail() { echo "FAIL: $*" >&2; exit 1; }
ok() { echo "ok: $*"; }

${CC:-cc} -O2 -Wall -Wextra -Werror -o "$TMP/iqprobe" "$SRC" || fail "build"
ok "build"

MEM=$TMP/mem
truncate -s $((0x60681000)) "$MEM"
cat > "$TMP/writer.c" <<'CEOF'
/* Fake baseband: noise + tone I/Q at 0xe78, a counter at 0xe00, a static
 * word at 0x100, written as fast as the CPU allows (like a real tap that
 * updates faster than it can be read). */
#include <fcntl.h>
#include <math.h>
#include <stdint.h>
#include <sys/mman.h>
#include <time.h>
int main(int argc, char **argv)
{
    int fd = open(argv[1], O_RDWR);
    volatile uint32_t *m = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x60680000);
    uint32_t k = 0, x = 1;
    int8_t ti[64], tq[64];
    time_t end = time(0) + 120;
    if (fd < 0 || m == MAP_FAILED) return 1;
    for (int j = 0; j < 64; j++) {
        ti[j] = (int8_t)(20 * cos(2 * M_PI * j / 64));
        tq[j] = (int8_t)(20 * sin(2 * M_PI * j / 64));
    }
    m[0x100 / 4] = 0x12345678;
    while (time(0) < end)
        for (int r = 0; r < 100000; r++) {
            int ni = 0, nq = 0;
            for (int s = 0; s < 4; s++) {           /* sum of uniforms ~ Gaussian */
                x = x * 1664525u + 1013904223u; ni += (int)(x >> 24) - 128;
                x = x * 1664525u + 1013904223u; nq += (int)(x >> 24) - 128;
            }
            k++;
            uint8_t i = (uint8_t)(ti[k & 63] + ni / 12), q = (uint8_t)(tq[k & 63] + nq / 12);
            m[0xe78 / 4] = (uint32_t)q << 8 | i;
            m[0xe00 / 4] = k;
        }
    return 0;
}
CEOF
${CC:-cc} -O2 -o "$TMP/writer" "$TMP/writer.c" -lm || fail "build writer"
"$TMP/writer" "$MEM" &
WPID=$!
sleep 1

"$TMP/iqprobe" sweep --mem "$MEM" --from 0x60680000 --to 0x60681000 --reads 4096 \
    --settle-us 0 --out "$TMP/sweep.tsv" 2>/dev/null || fail "sweep"
grep -q '^60680e78	.*LIVE' "$TMP/sweep.tsv" || fail "tap not flagged LIVE"
grep -q '^60680100	12345678	.*	-$' "$TMP/sweep.tsv" || fail "static register wrong"
[ "$(grep -vc '^#' "$TMP/sweep.tsv")" -eq 1024 ] || fail "sweep did not cover 1024 words"
ok "sweep flags live registers"

"$PY" "$ROOT/tools/iqprobe_analyze.py" sweep "$TMP/sweep.tsv" > "$TMP/sweep.txt"
grep -q '0x60680e78.*candidate tap' "$TMP/sweep.txt" || { cat "$TMP/sweep.txt"; fail "analyser missed the tap"; }
ok "sweep analyser ranks the tap"

# Crash resume: a partial result file plus a journal naming the next word.
grep -v '^6068008' "$TMP/sweep.tsv" | awk -F'\t' '/^#/ || $1 < "60680080"' > "$TMP/part.tsv"
printf '60680080\n' > "$TMP/part.tsv.cursor"
"$TMP/iqprobe" sweep --mem "$MEM" --from 0x60680000 --to 0x60680100 --reads 4 \
    --settle-us 0 --out "$TMP/part.tsv" 2>/dev/null || fail "resume sweep"
grep -q '^60680080	HANG' "$TMP/part.tsv" || fail "hung word not recorded"
grep -q '^60680084	' "$TMP/part.tsv" || fail "did not resume after hung word"
[ "$(grep -c '^60680080' "$TMP/part.tsv")" -eq 1 ] || fail "hung word read again"
ok "crash journal resume"

"$TMP/iqprobe" capture 0x60680e78 --mem "$MEM" --n 262144 --width 32 \
    --out "$TMP/tap.iqp" 2>/dev/null || fail "capture tap"
"$PY" "$ROOT/tools/iqprobe_analyze.py" capture "$TMP/tap.iqp" > "$TMP/tap.txt"
grep -q '\[lo16\].*' "$TMP/tap.txt" || fail "capture analysis"
grep -A5 '\[lo16\]' "$TMP/tap.txt" | grep -q 'I/Q-likeness [56]/6' || { cat "$TMP/tap.txt"; fail "tap not recognised"; }
ok "capture analyser recognises I/Q"

"$TMP/iqprobe" capture 0x60680e00 --mem "$MEM" --n 65536 --width 32 \
    --out "$TMP/ctr.iqp" 2>/dev/null || fail "capture counter"
"$PY" "$ROOT/tools/iqprobe_analyze.py" capture "$TMP/ctr.iqp" > "$TMP/ctr.txt"
grep -A5 '\[lo16\]' "$TMP/ctr.txt" | grep -q 'counter' || { cat "$TMP/ctr.txt"; fail "counter not recognised"; }
ok "capture analyser rejects a counter"

"$TMP/iqprobe" capture 0x60681060 --mem "$MEM" --n 64 --out "$TMP/x" 2>/dev/null \
    && fail "fence allowed the SPI block"
"$TMP/iqprobe" sweep --mem "$MEM" --from 0x6067fffc --out "$TMP/y" 2>/dev/null \
    && fail "fence allowed an address below the block"
ok "address fence"
echo "all iqprobe tests passed"
