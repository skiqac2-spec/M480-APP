ENTRY(_start)
MEMORY { ROM (rx) : ORIGIN = 0x08000000, LENGTH = 16M
         IWRAM (rwx) : ORIGIN = 0x03000000, LENGTH = 32K }
SECTIONS {
  .text : { *(.text.start) *(.text*) *(.rodata*) } > ROM
  .data : { *(.data*) *(.bss*) *(COMMON) } > IWRAM
}
