#!/bin/sh
# sweep.sh: resumable read-only sweep of the remaining address space. Host side.
# State: sweep.state (next address), sweep.hangs (addresses that hung), sweep.log (all results).
# Ranges: "start end stride". Known hangs and their 4 KiB page are skipped.
S=.; D=$(dirname "$0")
ST=$D/sweep.state; HG=$D/sweep.hangs; LOG=$D/sweep.log
touch $HG $LOG
printf '%s\n' 0x60260000 0x60636000 0x606a0000 | while read h; do grep -q "$h" $HG || echo $h >> $HG; done
# must be in ascending address order: the resume point (sweep.state) skips everything below it
RANGES="0x40000000 0x60000000 0x10000
0x60200000 0x60300000 0x1000
0x60400000 0x60500000 0x1000
0x60600000 0x60700000 0x1000
0x64000000 0x70000000 0x10000"
# upload the prober if missing (tmp is cleared on boot)
timeout 20 $S/gssh.sh 'test -x /tmp/wo/memprobe' || { timeout 60 $S/gput.sh 'mkdir -p /tmp/wo; cat > /tmp/wo/memprobe' < $D/memprobe && timeout 20 $S/gssh.sh 'chmod +x /tmp/wo/memprobe'; } || { echo "goggles not reachable"; exit 2; }
next=$(cat $ST 2>/dev/null || echo 0)
echo "$RANGES" | while read a e s; do
  [ $((e)) -le $((next)) ] && continue
  cur=$a; [ $((next)) -gt $((a)) ] && cur=$next
  while [ $((cur)) -lt $((e)) ]; do
    # chunk of up to 64 addresses, cut before the next known hang
    end=$((cur + 64 * s)); [ $end -gt $((e)) ] && end=$((e))
    for h in $(cat $HG); do hp=$((h & ~0xfff)); if [ $hp -ge $((cur)) ] && [ $hp -lt $end ]; then end=$hp; fi; done
    if [ $end -le $((cur)) ]; then echo "skip $(printf 0x%08x $cur) (known hang)" >> $LOG; cur=$((cur + s)); printf '0x%08x\n' $cur > $ST; continue; fi
    out=$(timeout 60 $S/gssh.sh "/tmp/wo/memprobe $(printf 0x%08x $cur) $(printf 0x%08x $end) $s 4" 2>/dev/null)
    echo "$out" | grep '^@' | grep -v 'stall' | grep -v '@[0-9a-f]* *$' >> $LOG
    last=$(echo "$out" | grep '^@' | tail -1)
    case "$last" in
      *ok*|*abort*|*exit*) cur=$end; printf '0x%08x\n' $cur > $ST ;;
      *) h=$(echo "$last" | sed 's/^@\([0-9a-f]*\).*/0x\1/'); [ -n "$h" ] || h=$(printf 0x%08x $cur)
         # a hang in a coarse (64 KiB) range usually means a whole switched-off block: jump to the next 16 MiB
         echo $h >> $HG
         if [ $((s)) -ge $((0x10000)) ]; then nx=$(( (h & ~0xffffff) + 0x1000000 )); else nx=$(( (h & ~0xfff) + s )); fi
         echo "skip $(printf 0x%08x $h)..$(printf 0x%08x $nx) after hang" >> $LOG
         printf '0x%08x\n' $nx > $ST
         echo "HANG at $h (logged; resume skips it). Power-cycle needed."; exit 1 ;;
    esac
  done
  next=0
done
st=$?; [ $st -ne 0 ] && exit $st
echo "sweep complete"
