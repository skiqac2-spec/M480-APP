    .section .text.start, "ax"
    .arm
    .global _start
_start:
    b reset
    .fill 156, 1, 0          @ logo area (not checked by emulators with HLE boot)
    .ascii "M480XROMTEST"    @ 0xA0 title
    .ascii "MXRT"            @ 0xAC game code
    .ascii "00"              @ 0xB0 maker
    .byte 0x96, 0, 0         @ 0xB2 fixed, unit, device
    .fill 7, 1, 0
    .byte 0, 0, 0, 0         @ version, checksum (unused), reserved
    .ascii "SRAM_V113\0\0\0"
reset:
    mov r0, #0x12            @ IRQ mode stack
    msr cpsr_c, r0
    ldr sp, =0x03007FA0
    mov r0, #0x1F            @ system mode
    msr cpsr_c, r0
    ldr sp, =0x03007F00
    ldr r0, =main
    bx r0
    .ltorg
