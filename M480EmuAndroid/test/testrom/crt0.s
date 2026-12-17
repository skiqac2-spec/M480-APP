@ GBA cartridge header + startup for the M480 mapper test ROM
    .section .header, "ax"
    .arm
    .global _start
_start:
    b       start
    .space  156             @ logo area (left blank: gpSP skips the BIOS check)
    .ascii  "M480MAPTEST "  @ title (12)
    .ascii  "M480"          @ game code
    .ascii  "01"            @ maker
    .byte   0x96, 0, 0
    .space  7
    .byte   0               @ version
    .byte   0               @ complement (fixed by make_rom.py)
    .space  2
    .global rominfo_blocks
rominfo_blocks:
    .word   0               @ file size / 4MB (patched by make_rom.py)
start:
    mov     r0, #0x12       @ IRQ mode stack
    msr     cpsr_c, r0
    ldr     sp, =0x03007FA0
    mov     r0, #0x1F       @ system mode stack
    msr     cpsr_c, r0
    ldr     sp, =0x03007F00
    @ copy .data
    ldr     r0, =__data_lma
    ldr     r1, =__data_start
    ldr     r2, =__data_end
1:  cmp     r1, r2
    ldrlt   r3, [r0], #4
    strlt   r3, [r1], #4
    blt     1b
    @ clear .bss
    ldr     r1, =__bss_start
    ldr     r2, =__bss_end
    mov     r3, #0
2:  cmp     r1, r2
    strlt   r3, [r1], #4
    blt     2b
    bl      main
3:  b       3b
    .ltorg

    .section .rodata
    .balign 4
    .global pass_strip, fail_strip, wait_strip
pass_strip: .incbin "build/pass.bin"
fail_strip: .incbin "build/fail.bin"
wait_strip: .incbin "build/wait.bin"
    .ascii "SRAM_V113"      @ save type signature (battery SRAM)
    .balign 4
