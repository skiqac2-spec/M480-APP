OUTPUT_ARCH(arm)
ENTRY(_start)
MEMORY {
  rom   : ORIGIN = 0x08000000, LENGTH = 1M
  iwram : ORIGIN = 0x03000000, LENGTH = 30K
}
SECTIONS {
  .text : {
    KEEP(*(.text.start))
    *(.text*) *(.rodata*) *(.glue_7) *(.glue_7t)
    . = ALIGN(4);
  } > rom
  .data : {
    __data_start = .;
    *(.data*)
    . = ALIGN(4);
    __data_end = .;
  } > iwram AT > rom
  __data_lma = LOADADDR(.data);
  .bss (NOLOAD) : {
    __bss_start = .;
    *(.bss*) *(COMMON)
    . = ALIGN(4);
    __bss_end = .;
  } > iwram
  /DISCARD/ : { *(.ARM.exidx*) *(.ARM.attributes) *(.comment) }
}
