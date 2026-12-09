#!/bin/sh
# One-shot: run the read-only baseband sweep and exit.
#
# Results go to the SD card, not /local (JFFS2 flash), so a crash journal can
# be fsync'd per register without wearing the userapp partition.
#
# Overrides (environment, $PLUGIN_DATA/iqprobe.env, or /record/iqprobe/iqprobe.env
# on the SD card, read in that order; the SD file wins):
#   IQPROBE_FROM   first address   (default 0x60680000)
#   IQPROBE_TO     end, exclusive  (default 0x60680800; 0x800-0xfff mirrors 0x000-0x7ff)
#   IQPROBE_READS  reads per word  (default 256)
#   IQPROBE_WIDTH  8, 16 or 32     (default 32)
#   IQPROBE_TAG    run label       (default run1; use e.g. idle / linked)
#   IQPROBE_OUT    results TSV     (default /record/iqprobe/sweep-<from>-<to>-<tag>.tsv)
#
# A finished results file is never re-swept: an existing file is resumed after
# its last word. Change IQPROBE_TAG for a new run (e.g. VTX linked).
#
# If the goggles hang during a sweep: power-cycle and start the plugin again.
# The word that hung is recorded as HANG and skipped; the sweep resumes.

DIR=$(cd "$(dirname "$0")" && pwd)
[ -n "${PLUGIN_DATA:-}" ] && [ -r "$PLUGIN_DATA/iqprobe.env" ] && . "$PLUGIN_DATA/iqprobe.env"
[ -r /record/iqprobe/iqprobe.env ] && . /record/iqprobe/iqprobe.env

FROM=${IQPROBE_FROM:-0x60680000}
TO=${IQPROBE_TO:-0x60680800}
READS=${IQPROBE_READS:-256}
WIDTH=${IQPROBE_WIDTH:-32}
TAG=${IQPROBE_TAG:-run1}
OUT=${IQPROBE_OUT:-/record/iqprobe/sweep-${FROM#0x}-${TO#0x}-$TAG.tsv}

MODE=${IQPROBE_MODE:-sweep}
if [ "$MODE" = "restore" ]; then
    exec "$DIR/bin/iqflip" restore
fi
if [ "$MODE" = "flip" ]; then
    mkdir -p /record/iqprobe || { echo "[iqprobe] cannot create /record/iqprobe"; exit 1; }
    if [ "${IQPROBE_RF_CONTAINED:-0}" != "1" ]; then
        echo "[iqflip] set IQPROBE_RF_CONTAINED=1 only with a dummy load / shielded setup"
        exit 2
    fi
    echo "[iqflip] run tiers=${IQPROBE_TIERS:-unref}"
    exec "$DIR/bin/iqflip" run --tiers "${IQPROBE_TIERS:-unref}" --i-have-rf-containment
fi
if [ "$MODE" = "watch" ]; then
    # Read-only round-robin watch: every word of FROM..TO once per pass, for
    # IQPROBE_WATCH_SECS, at 8/16/32-bit width. Closes the gap of the first
    # sweeps (each word seen for only ~1 ms, 32-bit only). Run three times:
    # width 32, 16 and 8, ideally while the goggles search / sweep. Words
    # flagged TAP? are sample-tap candidates for `iqprobe capture`.
    mkdir -p /record/iqprobe || { echo "[iqprobe] cannot create /record/iqprobe"; exit 1; }
    WSECS=${IQPROBE_WATCH_SECS:-20}
    WOUT=${IQPROBE_OUT:-/record/iqprobe/watch-w$WIDTH-$TAG.tsv}
    echo "[iqprobe] watch $FROM..$TO width=$WIDTH secs=$WSECS -> $WOUT"
    "$DIR/bin/iqprobe" watch --from "$FROM" --to "$TO" --width "$WIDTH" \
        --secs "$WSECS" --out "$WOUT"
    rc=$?
    echo "[iqprobe] exit $rc"
    [ "$rc" -eq 0 ] && grep -E 'TAP\?|^#' "$WOUT" | head -40
    exit $rc
fi
if [ "$MODE" = "spectrum" ]; then
    # Read-only RF-energy / power-spectrum sampler (no RF writes, no containment
    # needed). Samples the baseband sweep energy word and snapshots sweep-state
    # registers. Let the goggles scan / point them at a known VTX, then analyse
    # with tools/iqspectrum_analyze.py. See analysis/rtos-iq-hunt.md.
    mkdir -p /record/iqprobe || { echo "[iqprobe] cannot create /record/iqprobe"; exit 1; }
    SREG=${IQPROBE_SPEC_REG:-0x60680528}
    SDWELL=${IQPROBE_SPEC_DWELL_MS:-20}
    SSECS=${IQPROBE_SPEC_SECS:-30}
    SOUT=${IQPROBE_SPEC_OUT:-/record/iqprobe/spectrum-${IQPROBE_TAG:-run1}.tsv}
    echo "[iqprobe] spectrum reg=$SREG dwell=${SDWELL}ms secs=$SSECS -> $SOUT"
    exec "$DIR/bin/iqprobe" spectrum --reg "$SREG" --dwell-ms "$SDWELL" \
        --secs "$SSECS" --out "$SOUT"
fi

mkdir -p "$(dirname "$OUT")" || { echo "[iqprobe] cannot create $(dirname "$OUT")"; exit 1; }
echo "[iqprobe] sweep $FROM..$TO reads=$READS width=$WIDTH -> $OUT"
"$DIR/bin/iqprobe" sweep --from "$FROM" --to "$TO" --reads "$READS" \
    --width "$WIDTH" --out "$OUT"
rc=$?
echo "[iqprobe] exit $rc"
if [ "$rc" -eq 0 ]; then
    echo "[iqprobe] live registers:"
    grep -E 'LIVE|slow' "$OUT" | head -40
fi
exit "$rc"
