#!/bin/sh
cd /tmp/wo; wget -q -O wo http://192.168.3.1:8000/wo; chmod +x wo; mkdir -p /tmp/lz; rm -f /tmp/lz/*
for fw in $(wget -q -O - http://192.168.3.1:8000/lazy.list); do f=${fw%:*}; w=${fw#*:}
  echo "$f lazy $(./wo gcapl $w 60000 /tmp/lz/lz_$f.bin)"; echo "$f eager $(./wo gcap $w 60000 /tmp/lz/eg_$f.bin)"; done
for x in /tmp/lz/*.bin; do tftp -p -l $x -r ${x##*/} 192.168.3.1 6969; done
