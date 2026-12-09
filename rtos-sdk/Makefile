# make EX=bbhold          -> build/bbhold.elf, build/bbhold.img
# make EX=bbhold test     -> run the example's emulator test (examples/bbhold.test.py)
TC     ?= ../work/toolchains/arm-linux-musleabihf-cross/bin/arm-linux-musleabihf-
BASE   ?= ../work/gnd_extracted/a7_rtos.img
PY     ?= python3
EX     ?= bbhold
CFLAGS  = -Os -marm -march=armv7-a -mtune=cortex-a7 -mgeneral-regs-only -mfloat-abi=soft \
          -ffreestanding -fno-builtin -fno-common -fno-pic -fno-asynchronous-unwind-tables \
          -ffunction-sections -Wall -Wextra -Iinclude -DSDK_BUILD_ID=$(shell date +%s)
LDFLAGS = -nostdlib -static -Lld -T ld/rtos.ld --gc-sections

all: build/$(EX).img

build/%.o: examples/%.c include/*.h | build
	$(TC)gcc $(CFLAGS) -c -o $@ $<
build/sdk_runtime.o: ld/sdk_runtime.c | build
	$(TC)gcc $(CFLAGS) -c -o $@ $<
build/$(EX).elf: build/$(EX).o build/sdk_runtime.o ld/rtos.ld ld/symbols.ld
	$(TC)ld $(LDFLAGS) -Map build/$(EX).ldmap -o $@ build/$(EX).o build/sdk_runtime.o $$($(TC)gcc -mfloat-abi=soft -print-libgcc-file-name)
build/$(EX).img: build/$(EX).elf tools/rtospatch.py
	$(PY) tools/rtospatch.py --base $(BASE) --elf $< --out $@ --map build/$(EX).hooks
test: build/$(EX).img
	$(PY) tools/emu.py build/$(EX).img examples/$(EX).test.py
build:
	mkdir -p build
clean:
	rm -f build/*.o build/*.elf build/*.img build/*.ldmap build/*.hooks

.PHONY: all test clean
