#!/bin/sh
# Static ARMv7 build of wo.c with the bare-metal GCC (no libc; raw Linux EABI syscalls).
set -eu
cd "$(dirname "$0")"
arm-none-eabi-gcc -O2 -mcpu=cortex-a7 -marm -mfloat-abi=soft -ffreestanding -fno-builtin \
  -fno-tree-loop-distribute-patterns -nostdlib -static -Wl,-e,_start -Wl,--build-id=none \
  -o wo wo.c -lgcc
arm-none-eabi-strip wo
ls -l wo
