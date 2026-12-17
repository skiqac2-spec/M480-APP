ENTRY(_start)
MEMORY { rom : ORIGIN = 0x08000000, LENGTH = 0x7F00 }
SECTIONS {
  .text : { *(.text.start) *(.text*) *(.rodata*) } > rom
  /DISCARD/ : { *(.data*) *(.bss*) *(.ARM.*) *(.comment) }
}
