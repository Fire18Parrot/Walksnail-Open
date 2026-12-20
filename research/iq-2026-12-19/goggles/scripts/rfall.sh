#!/bin/sh
cd /tmp/wo; R=""; i=0; while [ $i -lt 128 ]; do R="$R $(printf 0x%02x $i)"; i=$((i+1)); done
./pinlo 0xaaaa6a62 40 & P=$!; sleep 1
./rfspi 5 20 $R > /tmp/rf5.txt; ./rfspi 7 20 $R > /tmp/rf7.txt; wait $P
tftp -p -l /tmp/rf5.txt -r rf5.txt 192.168.3.1 6969; tftp -p -l /tmp/rf7.txt -r rf7.txt 192.168.3.1 6969; echo RFALL-END
