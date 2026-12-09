/* Live patch: everything in one 1 MiB window the loader maps read-write-executable.
 * VA 0x88700000 (unmapped in the stock RTOS) -> PA 0x8e700000 (RTOS-reserved, unused DDR),
 * via a new L1 section entry. The loader writes the image through the RTOS's own
 * identity data mapping of 0x8e700000; the code runs at the VA. */
INCLUDE symbols.ld
PROVIDE(malloc = 0x8a0050c4);
PROVIDE(free = 0x8a00522c);
MEMORY { WIN (rwx) : ORIGIN = 0x88700000, LENGTH = 0xff000 }   /* 0x887ff000+: init flag page */
ENTRY(sdk_live_init)
SECTIONS {
  .text : { KEEP(*(.sdk_live)) KEEP(*(.sdk_init)) *(.text .text.*) *(.rodata .rodata.*) . = ALIGN(4); } > WIN
  .sdk_cli : { __cli_start = .; KEEP(*(.sdk_cli)) __cli_end = .; } > WIN
  .sdk_hooks : { __hooks_start = .; KEEP(*(.sdk_hooks)) __hooks_end = .; } > WIN
  .data : { __data_start = .; *(.data .data.*) . = ALIGN(4); __data_end = .; } > WIN
  __data_load = __data_start;                    /* loaded in place: the copy is a no-op */
  .bss (NOLOAD) : { __bss_start = .; *(.bss .bss.* COMMON) . = ALIGN(4); __bss_end = .; } > WIN
  /DISCARD/ : { *(.ARM.exidx*) *(.ARM.attributes) *(.comment) }
}
