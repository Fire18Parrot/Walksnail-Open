#!/bin/bash
cd "$(dirname "$0")/../.."
for cfg in "fixed:CMAX=0 K=0 LOSTR=0 EDGE=0 ADAPT=0" "limits:ADAPT=0" "adaptive:ADAPT=1"; do
  name=${cfg%%:*}; envs=${cfg#*:}
  for t in "none 0 0" "none 3 1" "obj 0 0" "step 0 0" "jump 0 0"; do set -- $t
    echo "$name $(env $envs SYN=$1 SC0=32 REF=lg/p10_2.bin nice -n 15 python3 cmp_c.py lg/p10_1.bin $2 $3 2>&1 | tail -1)"
  done
done
