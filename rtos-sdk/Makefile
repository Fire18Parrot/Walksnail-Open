# make EX=bbhold          -> build/bbhold.elf, build/bbhold.img
# make EX=bbhold live     -> build/bbhold.live.sh: load into the running RTOS over rtcmd, no reboot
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
build/sdk_%.o: ld/sdk_%.c include/*.h | build
	$(TC)gcc $(CFLAGS) -c -o $@ $<
RT = build/sdk_runtime.o build/sdk_live.o
build/$(EX).elf: build/$(EX).o $(RT) ld/rtos.ld ld/symbols.ld
	$(TC)ld $(LDFLAGS) -Map build/$(EX).ldmap -o $@ build/$(EX).o $(RT) $$($(TC)gcc -mfloat-abi=soft -print-libgcc-file-name)
build/$(EX).img: build/$(EX).elf tools/rtospatch.py
	$(PY) tools/rtospatch.py --base $(BASE) --elf $< --out $@ --map build/$(EX).hooks
build/$(EX).live.elf: build/$(EX).o $(RT) ld/live.ld ld/symbols.ld
	$(TC)ld -nostdlib -static -Lld -T ld/live.ld --gc-sections -Map build/$(EX).live.ldmap -o $@ build/$(EX).o $(RT) $$($(TC)gcc -mfloat-abi=soft -print-libgcc-file-name)
live: build/$(EX).live.elf tools/rtosload.py
	$(PY) tools/rtosload.py --base $(BASE) --elf $< --out build/$(EX).live.sh
# Examples with CLI_COMMAND()s are live patches: test them the way rtosload loads them.
test: build/$(EX).elf
	if $(TC)objdump -h $< | grep -q ' .sdk_cli '; then $(MAKE) build/$(EX).live.elf && \
	  $(PY) tools/emu.py --live $(BASE) build/$(EX).live.elf examples/$(EX).test.py; \
	else $(MAKE) build/$(EX).img && $(PY) tools/emu.py build/$(EX).img examples/$(EX).test.py; fi
build:
	mkdir -p build
clean:
	rm -f build/*.o build/*.elf build/*.img build/*.ldmap build/*.live.elf build/*.hooks build/*.live.sh

.PHONY: all live test clean
