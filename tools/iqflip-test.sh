#!/bin/sh
# Host-side test for the iqflip register-write experiment.
#
# Builds iqflip natively and runs it against a sparse file standing in for
# /dev/mem. A helper enforces a fake "hidden mux": when word 0x60680278 has
# bit 5 set, it fills the DDR buffer at 0x30140000 with changing data (a
# stand-in for a sample stream); otherwise that buffer stays quiet. The test
# checks that iqflip:
#   - refuses to write without the containment flag,
#   - never writes a deny-tier word,
#   - finds the fake mux bit and logs a HIT,
#   - restores every word it wrote (journal empty, memory unchanged),
#   - replays the journal on `restore`.
# Nothing on a device or in the repo is modified.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SRCDIR=$ROOT/plugin-layer/overlay/plugins/examples/iqprobe
TMP=$(mktemp -d /tmp/iqflip-test.XXXXXX)
PY=${PYTHON:-python3}
HPID=
cleanup() { [ -n "$HPID" ] && kill "$HPID" 2>/dev/null; rm -rf "$TMP"; }
trap cleanup EXIT HUP INT TERM
fail() { echo "FAIL: $*" >&2; exit 1; }
ok() { echo "ok: $*"; }

${CC:-cc} -O2 -Wall -Wextra -Werror -o "$TMP/iqflip" "$SRCDIR/src/iqflip.c" || fail "build"
ok "build"

# Minimal allowlist: one deny word, the fake-mux word (unref), a couple more.
cat > "$TMP/allow.tsv" <<'EOF'
# addr	tier	functions
6068001c	deny	ar_bb_init
60680278	unref	-
6068027c	other	true
60680300	unref	-
EOF

MEM=$TMP/mem
truncate -s $((0x60681000)) "$MEM"

# Fake hardware: poll the mux word; while bit5 set, churn the ddr0 buffer.
cat > "$TMP/hw.c" <<'EOF'
#include <fcntl.h>
#include <stdint.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
int main(int argc, char **argv)
{
    int fd = open(argv[1], O_RDWR);
    volatile uint32_t *bb = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x60680000);
    volatile uint32_t *ddr = mmap(0, 0x4000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x30140000);
    uint32_t k = 0;
    if (bb == MAP_FAILED || ddr == MAP_FAILED) return 1;
    for (;;) {
        if (bb[0x278 / 4] & (1u << 5))
            for (int i = 0; i < 0x1000; i++) ddr[i] = k++ * 2654435761u;
        usleep(200);
    }
}
EOF
${CC:-cc} -O2 -o "$TMP/hw" "$TMP/hw.c"
"$TMP/hw" "$MEM" & HPID=$!
sleep 1

# 1. refuses without containment flag
if "$TMP/iqflip" run --allow "$TMP/allow.tsv" --tiers unref --mem "$MEM" \
        --journal "$TMP/j" --log "$TMP/l" 2>/dev/null; then
    fail "ran without --i-have-rf-containment"
fi
ok "refuses without containment flag"

# 2. deny word cannot be targeted
if "$TMP/iqflip" run --allow "$TMP/allow.tsv" --only 0x6068001c --tiers unref \
        --i-have-rf-containment --mem "$MEM" --journal "$TMP/j" --log "$TMP/l" 2>/dev/null; then
    fail "wrote a deny-tier word"
fi
ok "refuses a deny-tier word"

# snapshot the whole BB block to prove nothing is left changed
before=$($PY - "$MEM" <<'EOF'
import sys,mmap,os,hashlib
fd=os.open(sys.argv[1],os.O_RDONLY)
m=mmap.mmap(fd,0x800,mmap.MAP_SHARED,mmap.PROT_READ,offset=0x60680000)
print(hashlib.sha256(m).hexdigest())
EOF
)

# 3. full run finds the fake mux bit
"$TMP/iqflip" run --allow "$TMP/allow.tsv" --tiers unref,other --i-have-rf-containment \
    --dwell-ms 20 --mem "$MEM" --journal "$TMP/j" --log "$TMP/l" 2>"$TMP/err" || fail "run"
grep -q '^60680278	00000020	.*	ddr0	.*	HIT' "$TMP/l" || { cat "$TMP/l"; fail "mux bit not found"; }
ok "finds the fake mux bit (bit5 of 0x60680278 -> ddr0)"

# 4. journal emptied and BB block unchanged after the run
[ ! -s "$TMP/j" ] || fail "journal not cleared after run"
after=$($PY - "$MEM" <<'EOF'
import sys,mmap,os,hashlib
fd=os.open(sys.argv[1],os.O_RDONLY)
m=mmap.mmap(fd,0x800,mmap.MAP_SHARED,mmap.PROT_READ,offset=0x60680000)
print(hashlib.sha256(m).hexdigest())
EOF
)
[ "$before" = "$after" ] || fail "BB block modified after run (not restored)"
ok "every write restored (block hash unchanged, journal empty)"

# 5. restore replays a left-over journal entry
kill "$HPID" 2>/dev/null; HPID=
$PY - "$MEM" <<'EOF'
import sys,mmap,os,struct
fd=os.open(sys.argv[1],os.O_RDWR)
m=mmap.mmap(fd,0x800,mmap.MAP_SHARED,offset=0x60680000)
struct.pack_into("<I",m,0x300,0xdeadbeef)   # simulate a left-over experimental value
EOF
printf '60680300 11223344\n' > "$TMP/j"
"$TMP/iqflip" restore --journal "$TMP/j" --mem "$MEM" 2>/dev/null || fail "restore"
got=$($PY - "$MEM" <<'EOF'
import sys,mmap,os,struct
fd=os.open(sys.argv[1],os.O_RDONLY)
m=mmap.mmap(fd,0x800,mmap.MAP_SHARED,mmap.PROT_READ,offset=0x60680000)
print("%08x"%struct.unpack_from("<I",m,0x300))
EOF
)
[ "$got" = "11223344" ] || fail "restore did not write the journalled value (got $got)"
ok "restore replays the journal"

echo "all iqflip tests passed"
