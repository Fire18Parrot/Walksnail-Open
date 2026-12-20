#!/bin/sh
# Nudge each analog-block byte, measure the radio frame period (BB 0x528), restore. Logged to SD before each write.
cd /tmp/wo
hx() { printf 0x%x $1; }
fp() { ./wo fper 0x60680528 ${1:-800} | sed 's/.*mean_ns \([0-9]*\).*/\1/'; }
R=0x60630008; o=$(./wo rd $R | cut -d" " -f2)
./wo wr $R 0xfffffff7 >/dev/null; usleep 100000; echo "control bbclk code3: $(fp)"; ./wo wr $R $o >/dev/null; usleep 200000
echo "baseline: $(fp)"
for spec in 0x60632040:8 0x606320a8:8 0x606320b8:8 0x606320d0:8 0x60632038:1 0x6063203c:1 0x606320d8:1 0x6063212c:1 0x60632104:1; do
  a=${spec%:*}; st=${spec#*:}; v=$(./wo rd $a | cut -d" " -f2)
  for d in $st -$st; do nv=$(hx $((v + d)))
    echo "$a $v->$nv" >> /record/wo-hunt.log; sync
    ./wo wr $a $nv >/dev/null; usleep 200000; r=$(fp); ./wo wr $a $v >/dev/null; usleep 150000
    echo "$a $v -> $nv : $r   (after restore $(fp 400))"
  done
done
