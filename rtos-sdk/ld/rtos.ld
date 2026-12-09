/* Patch image: code in the zero cave of the RTOS text, data/bss in reserved DDR. */
INCLUDE symbols.ld
/* libc names for the firmware heap (FreeRTOS heap_3 wrappers) */
PROVIDE(malloc = 0x8a0050c4);
PROVIDE(free = 0x8a00522c);
MEMORY {
  CAVE (rx)  : ORIGIN = 0x8a380000, LENGTH = 0x7f000   /* 0x8a3ff000.. reserved for trampolines */
  RAM  (rw)  : ORIGIN = 0x8e700000, LENGTH = 0xff000   /* below SDK_OUT; 0x8e7ffff8 = init flag */
}
ENTRY(sdk_runtime_init)
SECTIONS {
  .text : { KEEP(*(.sdk_init)) KEEP(*(.sdk_live)) *(.text .text.*) *(.rodata .rodata.*) . = ALIGN(4); } > CAVE
  .sdk_cli : { __cli_start = .; KEEP(*(.sdk_cli)) __cli_end = .; } > CAVE
  .sdk_hooks : { __hooks_start = .; KEEP(*(.sdk_hooks)) __hooks_end = .; } > CAVE
  .data : { __data_start = .; *(.data .data.*) . = ALIGN(4); __data_end = .; } > RAM AT > CAVE
  __data_load = LOADADDR(.data);
  .bss (NOLOAD) : { __bss_start = .; *(.bss .bss.* COMMON) . = ALIGN(4); __bss_end = .; } > RAM
  /DISCARD/ : { *(.ARM.exidx*) *(.ARM.attributes) *(.comment) }
}
