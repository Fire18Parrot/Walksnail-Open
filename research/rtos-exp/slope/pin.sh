#!/bin/sh
PATH=$PATH:/local/usr/bin:/tmp/wo; cd /tmp/wo; chmod +x bbcap; mkdir -p s6; rm -f s6/*
./bbcap 0x40c 2097152 0 0xbbbb7b62 > s6/p5909.bin 2> s6/p5909.txt
./bbcap 0x40c 2097152 0 0x0000c062 > s6/p5925.bin 2> s6/p5925.txt
./bbcap 0x40c 2097152 0 0xaaaaaa5b > s6/p5500.bin 2> s6/p5500.txt
./bbcap 0x40c 2097152 0 0xbbbb7b62 > s6/q5909.bin 2> s6/q5909.txt
memtool dump 0x606800d0 0x2c | od -An -tx4; cat s6/*.txt
