#!/bin/sh
cd /tmp/wo; wget -q -O wo http://192.168.3.1:8000/wo; chmod +x wo; mkdir -p /tmp/lw; rm -f /tmp/lw/*
for fw in $(wget -q -O - http://192.168.3.1:8000/lowide.list); do f=${fw%:*}; w=${fw#*:}
  echo "$f $(./wo gcap $w 60000 /tmp/lw/lw_$f.bin)"; done
for x in /tmp/lw/*.bin; do tftp -p -l $x -r ${x##*/} 192.168.3.1 6969; done
