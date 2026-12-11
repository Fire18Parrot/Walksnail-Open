#!/bin/sh
# p23sweep.sh PIN [MS] [SKIP]: run bbsweep over baseband 0x200-0x3ff, likeliest window-length words first.
# Run on the goggles (copy bbsweep and this script over). Log to a file; after a hang, power-cycle and resume
# with SKIP = trials already done (32 per word; the last "@OFF BIT" line tells where it stopped).
# Candidates hold a field equal to 8 or 0x100 at boot (could encode the 256-sample AGC window).
CAND="218 250 254 25c 264 268 288 290 2a8 2ac 2b4 2bc 2d0 304 310 314 31c 330 348 354 358 364 368 36c 37c 3d0"
# the rest of the boot-table words (runtime-written ones last: the firmware may overwrite a trial value)
REST="24c 398 204 20c 214 228 22c 238 23c 240 244 248 258 260 26c 270 278 280 284 28c 294 298 29c 2a0 2a4 2b0 2b8 2c0 2c4 2c8 2cc 2d4 2d8 2dc 2e0 2e4 2e8 2ec 2f0 2f4 2f8 2fc 30c 318 328 32c 334 338 33c 344 34c 350 35c 360 370 374 378 380 384 388 39c 3a0 3a4 3a8 3ac 3b0 3b4 3b8 3bc 3c0 3c4 3c8 3cc 3d4 3d8 3dc 3e0 3e4 3e8 3ec 3f0 3f4 3f8 3fc"
LATE="208 21c 230 274 27c 38c 390 394"
PIN=${1:?usage: p23sweep.sh PIN [MS] [SKIP]}; MS=${2:-30}; SKIP=${3:-0}
set --; for o in $CAND $REST $LATE; do set -- "$@" 0x$o; done
BBSWEEP_P23=1 exec ./bbsweep "$PIN" "$MS" "$SKIP" "$@"
