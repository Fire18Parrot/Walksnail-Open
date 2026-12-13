# Static armv7 (musl) tools for the Walksnail goggles.
#
#   make            build fbmirror + iwstats_test
#   make tools      build iwstats_test only
#   make clean
#
# Deploy (over SSH/Wi-Fi):
#   scp fbmirror root@goggles:/record/fbmirror/
#   scp iwstats_test root@goggles:/record/fbmirror/

CROSS ?= /home/cynyx/Documents/AnalogAvatar/Walksnail-Open/work/toolchains/arm-linux-musleabihf-cross/bin/arm-linux-musleabihf-
CXX    = $(CROSS)g++
CC     = $(CROSS)gcc
STRIP  = $(CROSS)strip

CXXFLAGS = -static -O2 -std=c++11 -Wall
CFLAGS   = -static -O2 -Wall

all: fbmirror iwstats_test

fbmirror: fbmirror.cpp toojpeg.cpp toojpeg.h
	$(CXX) $(CXXFLAGS) -o $@ fbmirror.cpp toojpeg.cpp
	$(STRIP) $@

iwstats_test: iwstats_test.c
	$(CC) $(CFLAGS) -o $@ $<
	$(STRIP) $@

tools: iwstats_test

clean:
	rm -f fbmirror iwstats_test

.PHONY: all tools clean
