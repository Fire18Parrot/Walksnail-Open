# Analog receiver tools for the goggles (ARM, static musl). Override CC for another toolchain.
# Use the cross toolchain unless the caller set CC explicitly (make's default CC is "cc").
ifeq ($(origin CC),default)
CC := ../../work/toolchains/arm-linux-musleabihf-cross/bin/arm-linux-musleabihf-gcc
endif
HOSTCC ?= cc
CFLAGS ?= -O2 -static -Wall
all: avlive bbw memprobe bbsweep chainph chainfast chainlag slotbw rfwatch iqrecv
avlive: avlive.c ; $(CC) $(CFLAGS) -pthread -o $@ $< -lm
bbw: bbw.c ; $(CC) $(CFLAGS) -o $@ $<
memprobe: memprobe.c ; $(CC) $(CFLAGS) -o $@ $<
bbsweep: bbsweep.c ; $(CC) $(CFLAGS) -o $@ $<
chainph: chainph.c ; $(CC) $(CFLAGS) -o $@ $< -lm
chainfast: chainfast.c ; $(CC) $(CFLAGS) -o $@ $< -lm
chainlag: chainlag.c ; $(CC) $(CFLAGS) -o $@ $< -lm
slotbw: slotbw.c ; $(CC) $(CFLAGS) -o $@ $< -lm
rfwatch: rfwatch.c ; $(CC) $(CFLAGS) -o $@ $< -lm
# raw I/Q receiver (AR8030-style tap): see ../../analysis/ar9201-analog-iq.md
iqrecv: iqrecv.c iqlib.h ; $(CC) $(CFLAGS) -o $@ $< -lm
# host test bench: synthesise NTSC -> FM -> 8-bit I/Q, decode, score, replay captures
iqtest: iqtest.c iqlib.h ; $(HOSTCC) -O2 -Wall -o $@ $< -lm
test: iqtest ; ./iqtest test
clean: ; rm -f avlive bbw memprobe bbsweep chainph iqrecv iqtest
.PHONY: all clean test
