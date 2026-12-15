#!/bin/bash
cd "$(dirname "$0")/../.."
for sd in 1 2 3 4 5 6 7 8; do
  SEED=$sd OMP_NUM_THREADS=2 nice -n 15 python3 simtrack.py sim_s$sd 12 2>&1 | tail -1
  CONFIGS="stack:ADAPT=0" SAVE=sim_s$sd/outs.npz OMP_NUM_THREADS=2 nice -n 15 python3 simeval.py sim_s$sd 2>&1 | tail -1
  rm -f sim_s$sd/renders.npy
done
echo GEN DONE
