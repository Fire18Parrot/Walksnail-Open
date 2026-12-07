#!/bin/sh
# One-shot: run the read-only baseband sweep and exit.
#
# Results go to the SD card, not /local (JFFS2 flash), so a crash journal can
# be fsync'd per register without wearing the userapp partition.
#
# Overrides (environment or $PLUGIN_DATA/iqprobe.env):
#   IQPROBE_FROM   first address   (default 0x60680600)
#   IQPROBE_TO     end, exclusive  (default 0x60681000)
#   IQPROBE_READS  reads per word  (default 256)
#   IQPROBE_WIDTH  8, 16 or 32     (default 32)
#   IQPROBE_OUT    results TSV     (default /record/iqprobe/sweep.tsv)
#
# If the goggles hang during a sweep: power-cycle and start the plugin again.
# The word that hung is recorded as HANG and skipped; the sweep resumes.

DIR=$(cd "$(dirname "$0")" && pwd)
[ -n "${PLUGIN_DATA:-}" ] && [ -r "$PLUGIN_DATA/iqprobe.env" ] && . "$PLUGIN_DATA/iqprobe.env"

FROM=${IQPROBE_FROM:-0x60680600}
TO=${IQPROBE_TO:-0x60681000}
READS=${IQPROBE_READS:-256}
WIDTH=${IQPROBE_WIDTH:-32}
OUT=${IQPROBE_OUT:-/record/iqprobe/sweep.tsv}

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
