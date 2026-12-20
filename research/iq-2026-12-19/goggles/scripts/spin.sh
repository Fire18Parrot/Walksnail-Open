#!/bin/sh
cd /tmp/wo; wget -q -O wo http://192.168.3.1:8000/wo; chmod +x wo; mkdir -p /tmp/sp; rm -f /tmp/sp/*
for s in 0 100 400; do for fw in 5916:0x9a999962 5928:0xcdcccc62 5500:0xabaaaa5b; do f=${fw%:*}; w=${fw#*:}
  echo "spin $s $f $(./wo gcapl $w 40000 /tmp/sp/sp_${s}_$f.bin $s)"; done; done
for x in /tmp/sp/*.bin; do tftp -p -l $x -r ${x##*/} 192.168.3.1 6969; done
