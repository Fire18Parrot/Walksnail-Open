#!/bin/sh
# msnap reading only parts of the block (gain words 0x408-0x410 always read): which range makes the pin work?
cd /tmp/wo; wget -q -O wo http://192.168.3.1:8000/wo; chmod +x wo; mkdir -p /tmp/rg; rm -f /tmp/rg/*
for rg in 0x000:0x800 0x408:0x40c 0x000:0x200 0x200:0x400 0x400:0x600 0x600:0x800; do lo=${rg%:*}; hi=${rg#*:}
  for fw in in:0xcdcc8c62 far:0xabaaaa5b; do f=${fw%:*}; w=${fw#*:}
    echo "$rg $f $(./wo msnap $w 300 /tmp/rg/rg_${lo}_${f}.bin $lo $hi)"; done; done
for x in /tmp/rg/*.bin; do tftp -p -l $x -r ${x##*/} 192.168.3.1 6969; done
