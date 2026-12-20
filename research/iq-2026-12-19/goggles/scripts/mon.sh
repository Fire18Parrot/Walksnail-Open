#!/bin/sh
# mon.sh -- MON_OUT experiment helpers (RAM-only; power-cycle undoes everything)
PADBASE=0x60633000
padword() { printf "0x%x" $((PADBASE + ($1/3)*4)); }
setfunc() { # pad func
  a=$(padword $1); sh=$(( ($1%3)*10 )); v=$(devmem $a)
  nv=$(( (v & ~(7<<sh)) | ($2<<sh) )); devmem $a 32 $nv
}
save() { for w in 0x60633084 0x60633088 0x6063308c 0x60633100 0x60633104 0x60633108 0x6063310c 0x60633110 0x60633114; do echo "$w $(devmem $w)"; done > /tmp/mon.saved; cat /tmp/mon.saved; }
restore() { while read a v; do devmem $a 32 $v; done < /tmp/mon.saved; echo restored; }
# poll <addr> <n>: distinct values and change count
poll() { n=${2:-200}; i=0; last=""; ch=0; : > /tmp/poll.txt
  while [ $i -lt $n ]; do v=$(devmem $1); echo $v >> /tmp/poll.txt; [ "$v" != "$last" ] && ch=$((ch+1)); last=$v; i=$((i+1)); done
  echo "$1 changes=$ch/$n distinct=$(sort -u /tmp/poll.txt | wc -l) sample=$(sort /tmp/poll.txt | uniq -c | sort -rn | head -4 | tr -s ' ' | tr '\n' ' ')"; }
