#!/bin/sh
# Step the baseband clock divider 0x606320b8 down from 200; measure frame period and gain-loop period; restore.
cd /tmp/wo; A=0x606320b8; o=$(./wo rd $A | cut -d" " -f2)
fp() { ./wo fper 0x60680528 600 | sed 's/.*mean_ns \([0-9]*\).*/\1/'; }
for n in ${*:-190 180 170 160}; do
  echo "bbdiv $n" >> /record/wo-hunt.log; sync
  ./wo wr $A $(printf 0x%x $n) >/dev/null; usleep 300000
  f=$(fp); g=$(./wo gper 1500000 ${GAP:-1500})
  echo "div $n: frame_ns $f | gain $g"
  case "$g" in "updates 0 "*) echo "gain loop dead at $n, stopping"; break;; esac
  [ -z "$f" ] || [ "$f" = "0" ] && { echo "frames stopped at $n"; break; }
done
./wo wr $A $o >/dev/null; usleep 300000; echo "restored $o: frame_ns $(fp) | gain $(./wo gper 1500000 ${GAP:-1500})"
