# Analog receiver tools for the goggles (ARM, static musl). Override CC for another toolchain.
CC ?= ../../work/toolchains/arm-linux-musleabihf-cross/bin/arm-linux-musleabihf-gcc
CFLAGS ?= -O2 -static -Wall
all: avlive bbw memprobe bbsweep chainph
avlive: avlive.c ; $(CC) $(CFLAGS) -pthread -o $@ $< -lm
bbw: bbw.c ; $(CC) $(CFLAGS) -o $@ $<
memprobe: memprobe.c ; $(CC) $(CFLAGS) -o $@ $<
clean: ; rm -f avlive bbw memprobe bbsweep chainph
.PHONY: all clean
bbsweep: bbsweep.c ; $(CC) $(CFLAGS) -o $@ $<
chainph: chainph.c ; $(CC) $(CFLAGS) -o $@ $< -lm
