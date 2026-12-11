#!/bin/sh
# rfsweep.sh PIN MS REG:VAL...: single-bit sweep of RF chip 0 (AR8003S, via the RTOS shell's write_rf_reg)
# looking for a faster AGC window. For each REG:VAL (VAL = the register's current value, from
# `rtcmd read_rf_reg 0xff` just before) and bit 0..7: print "@REG BIT", write VAL^bit, wait 30 ms, measure the
# gain-update intervals with gainhist (SUMMARY line: a faster window shows counts in the 2.7 us / 8.0 us bins
# or a lower median), write VAL back. A baseline is measured before every register. Runs on the goggles,
# needs ./gainhist. Only chip 0 is touched (its values are the ones read back); chip 1 keeps its own.
PIN=${1:?usage: rfsweep.sh PIN MS REG:VAL...}; MS=${2:?}; shift 2; CHIP=${RFCHIP:-0}
export PATH=/local/usr/bin:$PATH LD_LIBRARY_PATH=/local/usr/lib
for rv in "$@"; do
    r=$((0x${rv%%:*})); v=$((0x${rv#*:}))
    printf "%02x base %02x " $r $v; SUMMARY=1 ./gainhist "$PIN" "$MS"
    b=0
    while [ $b -lt 8 ]; do
        n=$(( v ^ (1 << b) ))
        printf "@%02x %d\n" $r $b
        rtcmd write_rf_reg $CHIP $r $n >/dev/null; usleep 30000
        printf "%02x %d %02x " $r $b $n; SUMMARY=1 ./gainhist "$PIN" "$MS"
        rtcmd write_rf_reg $CHIP $r $v >/dev/null; usleep 10000
        b=$((b + 1))
    done
done
echo DONE
